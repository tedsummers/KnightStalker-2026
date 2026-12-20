#define _POSIX_C_SOURCE 200809L
#include "knightstalker.h"
#include <ctype.h>
#include <inttypes.h>
#include "compat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Asynchronous stdin reader (zero-truncation getline, race-free stop/EOF) ---- */
#define CMD_QUEUE_CAP 128

static char           *g_cmd_queue[CMD_QUEUE_CAP];
static int             g_q_head = 0, g_q_tail = 0;
static bool            g_eof = false;
static bool            g_quit_requested = false;
static bool            g_searching = false;
static bool            g_searching_infinite = false;
static int             g_go_pending = 0;
static bool            g_stop_before_go = false;
static bool            g_ponderhit_before_go = false;

static ks_mutex_t g_q_mtx   = KS_MUTEX_INIT;
static ks_cond_t  g_q_cv    = KS_COND_INIT;
static ks_mutex_t g_out_mtx = KS_MUTEX_INIT;

static _Atomic bool    g_stop_flag      = false;
static _Atomic bool    g_ponderhit_flag = false;

static TranspositionTable g_tt = {0};

static char *trim_whitespace(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static bool is_go_cmd(const char *s) {
    return (strncmp(s, "go", 2) == 0) && (s[2] == '\0' || isspace((unsigned char)s[2]));
}

static void *stdin_reader_thread(void *arg) {
    (void)arg;
    char *raw = nullptr;
    size_t cap = 0;
    while (ks_read_line(stdin, &raw, &cap)) {
        char *line = trim_whitespace(raw);
        if (*line == '\0') continue;

        ks_mutex_lock(&g_q_mtx);

        if (strcmp(line, "stop") == 0) {
            if (g_searching) {
                atomic_store_explicit(&g_stop_flag, true, memory_order_release);
                ks_cond_broadcast(&g_q_cv);
            } else if (g_go_pending > 0) {
                g_stop_before_go = true;
                ks_cond_broadcast(&g_q_cv);
            }
            ks_mutex_unlock(&g_q_mtx);
            continue;
        }

        if (strcmp(line, "ponderhit") == 0) {
            if (g_searching) {
                atomic_store_explicit(&g_ponderhit_flag, true, memory_order_release);
                ks_cond_broadcast(&g_q_cv);
            } else if (g_go_pending > 0) {
                g_ponderhit_before_go = true;
                ks_cond_broadcast(&g_q_cv);
            }
            ks_mutex_unlock(&g_q_mtx);
            continue;
        }

        if (strcmp(line, "isready") == 0 && g_searching) {
            ks_mutex_unlock(&g_q_mtx);
            ks_mutex_lock(&g_out_mtx);
            fputs("readyok\n", stdout);
            fflush(stdout);
            ks_mutex_unlock(&g_out_mtx);
            continue;
        }

        bool is_quit = (strcmp(line, "quit") == 0);
        if (is_quit) {
            g_quit_requested = true;
            if (g_searching) {
                atomic_store_explicit(&g_stop_flag, true, memory_order_release);
            }
            ks_cond_broadcast(&g_q_cv);
        }

        while (((g_q_tail + 1) % CMD_QUEUE_CAP) == g_q_head) {
            ks_cond_wait(&g_q_cv, &g_q_mtx);
        }

        char *dup = ks_strdup(line);
        if (dup) {
            g_cmd_queue[g_q_tail] = dup;
            g_q_tail = (g_q_tail + 1) % CMD_QUEUE_CAP;
            if (is_go_cmd(line)) g_go_pending++;
            ks_cond_broadcast(&g_q_cv);
        }
        ks_mutex_unlock(&g_q_mtx);

        if (is_quit) break;
    }

    free(raw);

    ks_mutex_lock(&g_q_mtx);
    g_eof = true;
    if (g_searching && g_searching_infinite) {
        atomic_store_explicit(&g_stop_flag, true, memory_order_release);
    }
    ks_cond_broadcast(&g_q_cv);
    ks_mutex_unlock(&g_q_mtx);
    return nullptr;
}

static char *dequeue_command(void) {
    ks_mutex_lock(&g_q_mtx);
    while (g_q_head == g_q_tail && !g_eof) {
        ks_cond_wait(&g_q_cv, &g_q_mtx);
    }
    if (g_q_head == g_q_tail) {
        ks_mutex_unlock(&g_q_mtx);
        return nullptr;
    }
    char *cmd = g_cmd_queue[g_q_head];
    g_cmd_queue[g_q_head] = nullptr;
    g_q_head = (g_q_head + 1) % CMD_QUEUE_CAP;
    ks_cond_broadcast(&g_q_cv);
    ks_mutex_unlock(&g_q_mtx);
    return cmd;
}

/* ---- UCI PV Reporting ---- */

void uci_report_pv(const Engine *e, int depth, int16_t score, uint64_t total_nodes,
                   uint64_t total_tbhits, int hashfull) {
    int64_t elapsed = now_ms() - e->start_time_ms;
    if (elapsed < 1) elapsed = 1;
    uint64_t nps = (uint64_t)((total_nodes * UINT64_C(1000)) / (uint64_t)elapsed);

    char buf[2048];
    int pos = snprintf(buf, sizeof(buf), "info depth %d seldepth %d ", depth, e->seldepth);

    if (score >= SCORE_MATE_IN_MAX) {
        int plies = SCORE_MATE - score;
        int mate_moves = (plies + 1) / 2;
        if (mate_moves < 1) mate_moves = 1;
        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "score mate %d ", mate_moves);
    } else if (score <= -SCORE_MATE_IN_MAX) {
        int plies = SCORE_MATE + score;
        int mate_moves = (plies + 1) / 2;
        if (mate_moves < 1) mate_moves = 1;
        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "score mate -%d ", mate_moves);
    } else {
        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "score cp %d ", (int)score);
    }

    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos,
                    "nodes %" PRIu64 " nps %" PRIu64 " hashfull %d ",
                    total_nodes, nps, hashfull);
    if (total_tbhits > 0 || (e->opt_use_syzygy && syzygy_largest() > 0)) {
        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "tbhits %" PRIu64 " ", total_tbhits);
    }
    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "time %" PRId64 " pv", elapsed);

    for (int i = 0; i < e->root_pv_len && pos < (int)sizeof(buf) - 10; i++) {
        Move m = e->root_pv[i];
        if (m == MOVE_NONE) break;
        char mv_str[8];
        move_to_uci(m, mv_str);
        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, " %s", mv_str);
    }

    ks_mutex_lock(&g_out_mtx);
    fprintf(stdout, "%s\n", buf);
    fflush(stdout);
    ks_mutex_unlock(&g_out_mtx);
}

/* ---- UCI Command Handlers ---- */

static char *find_word_token(char *s, const char *word) {
    size_t wlen = strlen(word);
    for (char *p = s; *p; p++) {
        if (ks_strncasecmp(p, word, wlen) == 0) {
            bool left_ok  = (p == s || isspace((unsigned char)p[-1]));
            bool right_ok = (p[wlen] == '\0' || isspace((unsigned char)p[wlen]));
            if (left_ok && right_ok) return p;
        }
    }
    return nullptr;
}

static void handle_position(Engine *e, char *line) {
    char *p = line + 8;
    while (*p && isspace((unsigned char)*p)) p++;

    char *moves_ptr = find_word_token(p, "moves");
    if (moves_ptr) {
        *moves_ptr = '\0';
        moves_ptr += 5;
        while (*moves_ptr && isspace((unsigned char)*moves_ptr)) moves_ptr++;
    }

    p = trim_whitespace(p);

    if (ks_strncasecmp(p, "startpos", 8) == 0 && (p[8] == '\0' || isspace((unsigned char)p[8]))) {
        board_init_startpos(e);
    } else if (ks_strncasecmp(p, "fen", 3) == 0 && isspace((unsigned char)p[3])) {
        char *fen = p + 3;
        while (*fen && isspace((unsigned char)*fen)) fen++;
        if (!board_set_fen(e, fen)) {
            ks_mutex_lock(&g_out_mtx);
            fputs("info string invalid FEN, keeping startpos\n", stdout);
            fflush(stdout);
            ks_mutex_unlock(&g_out_mtx);
            board_init_startpos(e);
            return;
        }
    } else {
        return;
    }

    if (moves_ptr && *moves_ptr) {
        char *saveptr = nullptr;
        for (char *tok = ks_strtok_r(moves_ptr, " \t", &saveptr);
             tok != nullptr;
             tok = ks_strtok_r(nullptr, " \t", &saveptr)) {
            Move mv = MOVE_NONE;
            if (!parse_uci_move(e, tok, &mv) || !play_user_move(e, mv)) {
                break;
            }
        }
    }
}

static void handle_setoption(Engine *e, char *line) {
    char *name = find_word_token(line + 9, "name");
    if (!name) return;
    name += 4;
    while (*name && isspace((unsigned char)*name)) name++;

    char *val = find_word_token(name, "value");
    if (val) {
        *val = '\0';
        val += 5;
        val = trim_whitespace(val);
    }
    name = trim_whitespace(name);

    if (ks_strcasecmp(name, "Clear Hash") == 0) {
        tt_clear(&g_tt);
        return;
    }
    if (!val || *val == '\0') return;

    if (ks_strcasecmp(name, "Hash") == 0) {
        int mb = atoi(val);
        if (mb < 1) mb = 1;
        if (mb > MAX_HASH_MB) mb = MAX_HASH_MB;
        e->opt_hash_mb = mb;
        tt_init(&g_tt, (size_t)mb);
        e->tt = &g_tt;
    } else if (ks_strcasecmp(name, "Threads") == 0) {
        int t = atoi(val);
        if (t < 1) t = 1;
        if (t > MAX_THREADS) t = MAX_THREADS;
        e->opt_threads = t;
    } else if (ks_strcasecmp(name, "OwnBook") == 0) {
        e->opt_own_book = (ks_strcasecmp(val, "true") == 0);
        if (e->game_ply == 0 && e->from_startpos) {
            e->book_enabled = e->opt_own_book;
        }
    } else if (ks_strcasecmp(name, "GambitMode") == 0) {
        e->opt_gambit_mode = (ks_strcasecmp(val, "true") == 0);
        ks_mutex_lock(&g_out_mtx);
        fprintf(stdout, "info string Gambit opening book mode %s\n",
                e->opt_gambit_mode ? "enabled" : "disabled");
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
    } else if (ks_strcasecmp(name, "SpeculativeMode") == 0) {
        bool nv = (ks_strcasecmp(val, "true") == 0);
        if (nv != e->opt_speculative_mode) {
            e->opt_speculative_mode = nv;
            tt_clear(&g_tt);
        }
        ks_mutex_lock(&g_out_mtx);
        fprintf(stdout, "info string Speculative middlegame mode %s\n",
                e->opt_speculative_mode ? "enabled" : "disabled");
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
    } else if (ks_strcasecmp(name, "UCI_LimitStrength") == 0) {
        e->opt_limit_strength = (ks_strcasecmp(val, "true") == 0);
    } else if (ks_strcasecmp(name, "UCI_Elo") == 0) {
        int elo = atoi(val);
        if (elo < KS_UCI_ELO_MIN) elo = KS_UCI_ELO_MIN;
        if (elo > KS_UCI_ELO_MAX) elo = KS_UCI_ELO_MAX;
        e->opt_uci_elo = elo;
    } else if (ks_strcasecmp(name, "Ponder") == 0) {
        e->opt_ponder = (ks_strcasecmp(val, "true") == 0);
    } else if (ks_strcasecmp(name, "Move Overhead") == 0) {
        int ov = atoi(val);
        if (ov < 0) ov = 0;
        if (ov > 5000) ov = 5000;
        e->opt_move_overhead = ov;
    } else if (ks_strcasecmp(name, "UseSyzygy") == 0) {
        e->opt_use_syzygy = (ks_strcasecmp(val, "true") == 0);
        ks_mutex_lock(&g_out_mtx);
        fprintf(stdout, "info string Syzygy tablebase probing %s\n",
                e->opt_use_syzygy ? "enabled" : "disabled");
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
    } else if (ks_strcasecmp(name, "SyzygyPath") == 0) {
        syzygy_init(val);
        unsigned largest = syzygy_largest();
        ks_mutex_lock(&g_out_mtx);
        if (largest > 0) {
            fprintf(stdout, "info string Loaded Syzygy tablebases up to %u pieces\n", largest);
        } else {
            fputs("info string Syzygy tablebases cleared or none found\n", stdout);
        }
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
    } else if (ks_strcasecmp(name, "SyzygyProbeDepth") == 0) {
        int d = atoi(val);
        if (d < 1) d = 1;
        if (d > 100) d = 100;
        e->opt_syzygy_probe_depth = d;
    } else if (ks_strcasecmp(name, "SyzygyProbeLimit") == 0) {
        int lim = atoi(val);
        if (lim < 0) lim = 0;
        if (lim > 7) lim = 7;
        e->opt_syzygy_probe_limit = lim;
    } else if (ks_strcasecmp(name, "Syzygy50MoveRule") == 0) {
        e->opt_syzygy_50_move_rule = (ks_strcasecmp(val, "true") == 0);
    } else if (ks_strcasecmp(name, "UseFelicity") == 0) {
        e->opt_use_felicity = (ks_strcasecmp(val, "true") == 0);
        ks_mutex_lock(&g_out_mtx);
        fprintf(stdout, "info string Felicity DTM tablebase probing %s\n",
                e->opt_use_felicity ? "enabled" : "disabled");
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
    } else if (ks_strcasecmp(name, "FelicityPath") == 0) {
        int n = felicity_init(val);
        ks_mutex_lock(&g_out_mtx);
        if (n > 0) {
            fprintf(stdout, "info string Loaded Felicity DTM tablebases (%d endgames)\n", n);
        } else if (!felicity_available()) {
            fputs("info string Felicity DTM support not compiled in this build\n", stdout);
        } else {
            fputs("info string Felicity DTM tablebases cleared or none found\n", stdout);
        }
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
    } else if (ks_strcasecmp(name, "FelicityRootProbe") == 0) {
        e->opt_felicity_root_probe = (ks_strcasecmp(val, "true") == 0);
    }
}

static void handle_felicity_check(Engine *e, char *line) {
    char *arg = line + 8;
    while (*arg && isspace((unsigned char)*arg)) arg++;
    arg = trim_whitespace(arg);

    char fen[128];
    int hm = e->halfmove_clock;
    Engine tmp;
    const Engine *target = e;

    if (*arg != '\0') {
        memset(&tmp, 0, sizeof(tmp));
        if (!board_set_fen(&tmp, arg)) {
            ks_mutex_lock(&g_out_mtx);
            fputs("info string Felicity check: invalid FEN\n", stdout);
            fflush(stdout);
            ks_mutex_unlock(&g_out_mtx);
            return;
        }
        target = &tmp;
        hm = tmp.halfmove_clock;
        snprintf(fen, sizeof(fen), "%s", arg);
    } else {
        board_to_fen(e, fen, sizeof(fen));
    }

    if (!e->opt_use_felicity) {
        ks_mutex_lock(&g_out_mtx);
        fputs("info string Felicity check: disabled (setoption name UseFelicity value true)\n", stdout);
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
        return;
    }

    if (felicity_num_tables() <= 0) {
        ks_mutex_lock(&g_out_mtx);
        fputs("info string Felicity check: no tables loaded (setoption name FelicityPath value <dir>)\n", stdout);
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
        return;
    }

    int pieces = bb_popcount(target->occ_all);
    FelicityResult fr;
    if (!felicity_probe(fen, hm, true, &fr) || !fr.valid) {
        ks_mutex_lock(&g_out_mtx);
        fprintf(stdout, "info string Felicity check: position not in tables (%d pieces)\n", pieces);
        fflush(stdout);
        ks_mutex_unlock(&g_out_mtx);
        return;
    }

    ks_mutex_lock(&g_out_mtx);
    if (fr.wdl > 0) {
        fprintf(stdout,
                "info string Felicity DTM: Mate in %d (%d plies) | 50-move: %s (hm=%d) | best: %s\n",
                fr.dtm_moves, fr.dtm_plies, fr.fifty_safe ? "safe" : "exceeds-50-move-rule",
                hm, fr.best_move[0] ? fr.best_move : "(none)");
    } else if (fr.wdl < 0) {
        fprintf(stdout,
                "info string Felicity DTM: Mated in %d (%d plies) | 50-move: %s (hm=%d) | best: %s\n",
                fr.dtm_moves, fr.dtm_plies, fr.fifty_safe ? "safe" : "exceeds-50-move-rule",
                hm, fr.best_move[0] ? fr.best_move : "(none)");
    } else {
        fprintf(stdout,
                "info string Felicity DTM: Draw | best: %s\n",
                fr.best_move[0] ? fr.best_move : "(none)");
    }
    if (fr.pv_len > 0) {
        fprintf(stdout, "info string Felicity PV (%d plies): %s\n", fr.pv_len, fr.pv);
    }
    if (syzygy_largest() > 0 && pieces <= (int)syzygy_largest() && target->castling == 0) {
        Move syz_mv = MOVE_NONE;
        int16_t syz_sc = 0;
        int syz_dtz = 0;
        if (syzygy_probe_root(target, &syz_mv, &syz_sc, &syz_dtz)) {
            char smv[8];
            move_to_uci(syz_mv, smv);
            fprintf(stdout, "info string Syzygy compare: best=%s dtz=%d score=%dcp\n",
                    smv, syz_dtz, (int)syz_sc);
        }
    }
    fflush(stdout);
    ks_mutex_unlock(&g_out_mtx);
}

static void handle_go(Engine *e, char *line) {
    int64_t wtime = 0, btime = 0, winc = 0, binc = 0, movetime = 0;
    bool has_wtime = false, has_btime = false, has_movetime = false;
    int movestogo = 0, depth = 0, mate = 0;
    uint64_t nodes = 0;
    bool infinite = false, ponder = false;

    char *saveptr = nullptr;
    for (char *tok = ks_strtok_r(line + 2, " \t", &saveptr);
         tok != nullptr;
         tok = ks_strtok_r(nullptr, " \t", &saveptr)) {
        if (ks_strcasecmp(tok, "wtime") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) { wtime = atoll(tok); has_wtime = true; }
        } else if (ks_strcasecmp(tok, "btime") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) { btime = atoll(tok); has_btime = true; }
        } else if (ks_strcasecmp(tok, "winc") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) winc = atoll(tok);
        } else if (ks_strcasecmp(tok, "binc") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) binc = atoll(tok);
        } else if (ks_strcasecmp(tok, "movetime") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) { movetime = atoll(tok); has_movetime = true; }
        } else if (ks_strcasecmp(tok, "movestogo") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) movestogo = atoi(tok);
        } else if (ks_strcasecmp(tok, "depth") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) depth = atoi(tok);
        } else if (ks_strcasecmp(tok, "mate") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) mate = atoi(tok);
        } else if (ks_strcasecmp(tok, "nodes") == 0) {
            tok = ks_strtok_r(nullptr, " \t", &saveptr);
            if (tok) nodes = strtoull(tok, nullptr, 10);
        } else if (ks_strcasecmp(tok, "infinite") == 0) {
            infinite = true;
        } else if (ks_strcasecmp(tok, "ponder") == 0) {
            ponder = true;
        }
    }

    e->max_depth      = (depth > 0) ? depth : (MAX_PLY - 4);
    e->node_limit     = nodes;
    e->pondering      = ponder;
    e->silent         = false;
    e->time_limited   = false;
    e->fixed_movetime = false;
    e->soft_limit_ms  = 0;
    e->hard_limit_ms  = 0;

    int64_t overhead = (int64_t)e->opt_move_overhead;

    if (!infinite && mate == 0) {
        if (has_movetime) {
            int64_t eff = movetime - overhead;
            if (eff < 1) eff = 1;
            e->time_limited   = true;
            e->fixed_movetime = true;
            e->soft_limit_ms  = eff;
            e->hard_limit_ms  = eff;
        } else {
            int64_t my_time = (e->stm == WHITE) ? wtime : btime;
            int64_t my_inc  = (e->stm == WHITE) ? winc  : binc;
            bool clock_given = (e->stm == WHITE) ? has_wtime : has_btime;
            if (my_inc < 0) my_inc = 0;
            if (clock_given) {
                e->time_limited = true;
                int64_t safe_time = my_time - overhead;
                if (safe_time <= 1) {
                    e->soft_limit_ms = 1;
                    e->hard_limit_ms = 1;
                } else {
                    int mtg = (movestogo > 0) ? movestogo : 22;
                    int64_t base = (mtg == 1)
                        ? ((safe_time * 3) / 5)
                        : (safe_time / mtg + (my_inc * 3) / 4);
                    if (base > safe_time / 2 && mtg > 1) base = safe_time / 2;
                    if (base < 5) base = 5;
                    e->soft_limit_ms = (base * 78) / 100;
                    if (e->soft_limit_ms < 1) e->soft_limit_ms = 1;
                    e->hard_limit_ms = (base * 22) / 10;
                    int64_t max_hard = (mtg > 1) ? ((safe_time * 3) / 5) : ((safe_time * 4) / 5);
                    if (e->hard_limit_ms > max_hard) {
                        e->hard_limit_ms = max_hard;
                    }
                    if (e->hard_limit_ms < 1) e->hard_limit_ms = 1;
                    if (e->soft_limit_ms > e->hard_limit_ms) {
                        e->soft_limit_ms = e->hard_limit_ms;
                    }
                }
            }
        }
    }

    ks_mutex_lock(&g_q_mtx);
    if (g_go_pending > 0) g_go_pending--;
    bool is_inf_or_ponder = (infinite || ponder);
    bool already_stopped  = g_stop_before_go || (is_inf_or_ponder && (g_eof || g_quit_requested));
    bool already_phit     = g_ponderhit_before_go;
    g_stop_before_go      = false;
    g_ponderhit_before_go = false;
    atomic_store_explicit(&g_stop_flag, already_stopped, memory_order_release);
    atomic_store_explicit(&g_ponderhit_flag, already_phit, memory_order_release);
    g_searching          = true;
    g_searching_infinite = is_inf_or_ponder;
    ks_mutex_unlock(&g_q_mtx);

    Move best = (mate > 0) ? search_mate(e, mate) : search_best_move(e);

    ks_mutex_lock(&g_q_mtx);
    while ((infinite || e->pondering) &&
           !atomic_load_explicit(&g_stop_flag, memory_order_acquire) &&
           !g_eof && !g_quit_requested) {
        if (e->pondering && atomic_load_explicit(&g_ponderhit_flag, memory_order_acquire)) {
            e->pondering = false;
            break;
        }
        ks_cond_wait(&g_q_cv, &g_q_mtx);
    }
    g_searching          = false;
    g_searching_infinite = false;
    ks_mutex_unlock(&g_q_mtx);

    char best_str[8];
    move_to_uci(best, best_str);

    /* Validate legal ponder move from PV[1] if Ponder enabled */
    if (e->opt_ponder && e->root_pv_len >= 2 && best != MOVE_NONE) {
        Move pm = e->root_pv[1];
        bool valid_ponder = false;
        do_move(e, 0, best);
        Move legal[MAX_MOVES];
        int n = gen_legal_moves(e, legal);
        for (int i = 0; i < n; i++) {
            if (legal[i] == pm) { valid_ponder = true; break; }
        }
        undo_move(e, 0, best);

        if (valid_ponder) {
            char ponder_str[8];
            move_to_uci(pm, ponder_str);
            ks_mutex_lock(&g_out_mtx);
            fprintf(stdout, "bestmove %s ponder %s\n", best_str, ponder_str);
            fflush(stdout);
            ks_mutex_unlock(&g_out_mtx);
            return;
        }
    }

    ks_mutex_lock(&g_out_mtx);
    fprintf(stdout, "bestmove %s\n", best_str);
    fflush(stdout);
    ks_mutex_unlock(&g_out_mtx);
}

void uci_loop(void) {
    static Engine engine;
    memset(&engine, 0, sizeof(engine));
    engine.opt_own_book            = true;
    engine.opt_gambit_mode         = false;
    engine.opt_speculative_mode    = false;
    engine.opt_limit_strength      = false;
    engine.opt_uci_elo             = KS_UCI_ELO_DEFAULT;
    engine.opt_ponder              = false;
    engine.opt_hash_mb             = 64;
    engine.opt_threads             = 1;
    engine.opt_move_overhead       = 10;
    engine.opt_use_syzygy          = true;
    engine.opt_syzygy_probe_depth  = 1;
    engine.opt_syzygy_probe_limit  = 7;
    engine.opt_syzygy_50_move_rule = true;
    engine.opt_use_felicity        = true;
    engine.external_stop           = &g_stop_flag;
    engine.ponderhit_flag          = &g_ponderhit_flag;

    bitboard_init();
    endgame_init();
    tt_init(&g_tt, (size_t)engine.opt_hash_mb);
    engine.tt = &g_tt;

    board_init_startpos(&engine);
    search_clear_all(&engine);

    ks_thread_t reader;
    ks_thread_create(&reader, stdin_reader_thread, nullptr);

    char *line = nullptr;
    while ((line = dequeue_command()) != nullptr) {
        if (strcmp(line, "uci") == 0) {
            ks_mutex_lock(&g_out_mtx);
            fprintf(stdout,
                    "id name " KS_ENGINE_NAME "\n"
                    "id author KnightStalker 2026 Team\n"
                    "option name Hash type spin default 64 min 1 max %d\n"
                    "option name Threads type spin default 1 min 1 max %d\n"
                    "option name OwnBook type check default true\n"
                    "option name GambitMode type check default false\n"
                    "option name SpeculativeMode type check default false\n"
                    "option name UCI_LimitStrength type check default false\n"
                    "option name UCI_Elo type spin default %d min %d max %d\n"
                    "option name Ponder type check default false\n"
                    "option name Move Overhead type spin default 10 min 0 max 5000\n"
                    "option name UseSyzygy type check default true\n"
                    "option name SyzygyPath type string default <empty>\n"
                    "option name SyzygyProbeDepth type spin default 1 min 1 max 100\n"
                    "option name Syzygy50MoveRule type check default true\n"
                    "option name SyzygyProbeLimit type spin default 7 min 0 max 7\n"
                    "option name UseFelicity type check default true\n"
                    "option name FelicityPath type string default <empty>\n"
                    "option name FelicityRootProbe type check default false\n"
                    "option name Clear Hash type button\n"
                    "uciok\n",
                    MAX_HASH_MB, MAX_THREADS,
                    KS_UCI_ELO_DEFAULT, KS_UCI_ELO_MIN, KS_UCI_ELO_MAX);
            fflush(stdout);
            ks_mutex_unlock(&g_out_mtx);
        } else if (strcmp(line, "isready") == 0) {
            ks_mutex_lock(&g_out_mtx);
            fputs("readyok\n", stdout);
            fflush(stdout);
            ks_mutex_unlock(&g_out_mtx);
        } else if (strcmp(line, "ucinewgame") == 0) {
            tt_clear(&g_tt);
            board_init_startpos(&engine);
            search_clear_all(&engine);
        } else if (ks_strncasecmp(line, "setoption", 9) == 0 && isspace((unsigned char)line[9])) {
            handle_setoption(&engine, line);
        } else if (ks_strncasecmp(line, "position", 8) == 0 && isspace((unsigned char)line[8])) {
            handle_position(&engine, line);
        } else if (is_go_cmd(line)) {
            handle_go(&engine, line);
        } else if (ks_strncasecmp(line, "felicity", 8) == 0 &&
                   (line[8] == '\0' || isspace((unsigned char)line[8]))) {
            handle_felicity_check(&engine, line);
        } else if (strcmp(line, "quit") == 0) {
            free(line);
            break;
        }
        free(line);
    }

    ks_mutex_lock(&g_q_mtx);
    while (g_q_head != g_q_tail) {
        free(g_cmd_queue[g_q_head]);
        g_cmd_queue[g_q_head] = nullptr;
        g_q_head = (g_q_head + 1) % CMD_QUEUE_CAP;
    }
    ks_mutex_unlock(&g_q_mtx);

    ks_thread_join(reader);
    felicity_free();
    syzygy_free();
    tt_free(&g_tt);
}

/* ---- Built-in Perft & Bench CLI ---- */

static uint64_t perft_rec(Engine *e, int depth, int ply) {
    if (depth <= 0) return 1ULL;
    if (ply >= MAX_PLY - 1) return 0ULL;

    Move moves[MAX_MOVES];
    int n = gen_legal_moves(e, moves);
    if (depth == 1) return (uint64_t)n; /* Bulk-counting leaf optimization */

    uint64_t nodes = 0;
    for (int i = 0; i < n; i++) {
        do_move(e, ply, moves[i]);
        nodes += perft_rec(e, depth - 1, ply + 1);
        undo_move(e, ply, moves[i]);
    }
    return nodes;
}

static int run_bench(int depth, int threads) {
    static Engine e;
    memset(&e, 0, sizeof(e));
    e.opt_own_book            = false;
    e.opt_gambit_mode         = false;
    e.opt_speculative_mode    = false;
    e.opt_threads             = threads;
    e.opt_hash_mb             = 64;
    e.opt_use_syzygy          = true;
    e.opt_syzygy_probe_depth  = 1;
    e.opt_syzygy_probe_limit  = 7;
    e.opt_syzygy_50_move_rule = true;
    e.opt_use_felicity        = true;
    e.max_depth               = depth;
    e.silent                  = true;

    bitboard_init();
    endgame_init();
    TranspositionTable bench_tt = {0};
    tt_init(&bench_tt, 64);
    e.tt = &bench_tt;

    static const char *fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r1bqk2r/pp1n1ppp/2pbpn2/3p4/2PP4/2N1PN2/PP2BPPP/R1BQK2R w KQkq - 0 7",
        "8/5pk1/6p1/3p3p/3P3P/5PP1/6K1/8 w - - 0 1",
        "2r3k1/5ppp/p3p3/1p6/3R4/P4P2/1P4PP/6K1 w - - 0 1",
    };

    uint64_t total_nodes = 0;
    int64_t t0 = now_ms();
    for (size_t i = 0; i < sizeof(fens) / sizeof(fens[0]); i++) {
        tt_clear(&bench_tt);
        board_set_fen(&e, fens[i]);
        search_clear_all(&e);
        Move m = search_best_move(&e);
        char mstr[8];
        move_to_uci(m, mstr);
        printf("pos %zu: best=%s score=%dcp nodes=%" PRIu64 "\n",
               i + 1, mstr, (int)e.best_score, e.nodes);
        total_nodes += e.nodes;
    }
    int64_t dt = now_ms() - t0;
    if (dt < 1) dt = 1;
    printf("bench[Bitboard](%zu-bit, d=%d, t=%d): %" PRIu64 " nodes in %" PRId64 " ms (%" PRIu64 " nps)\n",
           sizeof(void *) * 8u, depth, threads, total_nodes, dt,
           (uint64_t)((total_nodes * UINT64_C(1000)) / (uint64_t)dt));

    tt_free(&bench_tt);
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);

    if (argc >= 2 && strcmp(argv[1], "--version") == 0) {
        printf(KS_ENGINE_NAME " (%zu-bit, sizeof(void*)=%zu)\n",
               sizeof(void *) * 8u, sizeof(void *));
        return 0;
    }

    if (argc >= 3 && strcmp(argv[1], "--perft") == 0) {
        static Engine e;
        memset(&e, 0, sizeof(e));
        int depth = atoi(argv[2]);
        if (depth < 0) depth = 0;
        if (depth > MAX_PLY - 2) depth = MAX_PLY - 2;
        if (argc >= 4) {
            if (!board_set_fen(&e, argv[3])) {
                fprintf(stderr, "Invalid FEN\n");
                return 1;
            }
        } else {
            board_init_startpos(&e);
        }
        int64_t t0 = now_ms();
        uint64_t nodes = perft_rec(&e, depth, 0);
        int64_t dt = now_ms() - t0;
        if (dt < 1) dt = 1;
        printf("perft(%d) = %" PRIu64 " nodes (%" PRId64 " ms, %" PRIu64 " nps)\n",
               depth, nodes, dt, (uint64_t)((nodes * UINT64_C(1000)) / (uint64_t)dt));
        return 0;
    }

    if (argc >= 3 && strcmp(argv[1], "--felicity") == 0) {
        if (!felicity_available()) {
            fprintf(stderr, "Felicity DTM support is not compiled in this build.\n");
            return 1;
        }
        int n = felicity_init(argv[2]);
        if (n <= 0) {
            fprintf(stderr, "No Felicity tables found in: %s\n", argv[2]);
            return 1;
        }
        printf("Loaded %d Felicity DTM endgames from %s\n", n, argv[2]);
        const char *default_fens[] = {
            "8/8/8/1p6/5P2/8/2k2PK1/8 w - - 0 1",
            "8/8/8/8/8/3k4/3p4/3K4 b - - 0 1",
            "4k3/8/8/8/8/8/4P3/4K3 w - - 0 1",
        };
        int count = (argc >= 4) ? 1 : 3;
        for (int i = 0; i < count; i++) {
            const char *fen = (argc >= 4) ? argv[3] : default_fens[i];
            Engine tmp;
            memset(&tmp, 0, sizeof(tmp));
            int hm = 0;
            if (board_set_fen(&tmp, fen)) hm = tmp.halfmove_clock;
            FelicityResult fr;
            if (felicity_probe(fen, hm, true, &fr) && fr.valid) {
                printf("FEN: %s\n", fen);
                if (fr.wdl > 0) {
                    printf("  DTM: Mate in %d (%d plies) | 50-move: %s | best: %s\n",
                           fr.dtm_moves, fr.dtm_plies, fr.fifty_safe ? "safe" : "exceeds-50-move", fr.best_move);
                } else if (fr.wdl < 0) {
                    printf("  DTM: Mated in %d (%d plies) | 50-move: %s | best: %s\n",
                           fr.dtm_moves, fr.dtm_plies, fr.fifty_safe ? "safe" : "exceeds-50-move", fr.best_move);
                } else {
                    printf("  DTM: Draw | best: %s\n", fr.best_move);
                }
                if (fr.pv_len > 0) {
                    printf("  PV (%d plies): %s\n", fr.pv_len, fr.pv);
                }
            } else {
                printf("FEN: %s -> not found in tables\n", fen);
            }
        }
        felicity_free();
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "--bench") == 0) {
        int depth   = (argc >= 3) ? atoi(argv[2]) : 13;
        int threads = (argc >= 4) ? atoi(argv[3]) : 1;
        if (depth < 1) depth = 1;
        if (threads < 1) threads = 1;
        if (threads > MAX_THREADS) threads = MAX_THREADS;
        return run_bench(depth, threads);
    }

    uci_loop();
    return 0;
}
