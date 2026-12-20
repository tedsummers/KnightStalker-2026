#define _POSIX_C_SOURCE 200809L
#include "compat.h"
#include "knightstalker.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- LMR Table (128x64: zero artificial depth cap up to MAX_PLY!) ---- */
static int8_t    LMR_TABLE[MAX_PLY][64];
static ks_once_t LMR_ONCE = KS_ONCE_INIT;

static void init_lmr_table(void) {
    for (int d = 0; d < MAX_PLY; d++) {
        for (int m = 0; m < 64; m++) {
            if (d == 0 || m == 0) {
                LMR_TABLE[d][m] = 0;
            } else {
                int r = (int)(0.75 + log((double)d) * log((double)m) / 2.25);
                LMR_TABLE[d][m] = (int8_t)(r > 0 ? r : 0);
            }
        }
    }
}

int64_t now_ms(void) {
    return ks_now_ms();
}

void move_to_uci(Move m, char out[8]) {
    if (m == MOVE_NONE) {
        strcpy(out, "0000");
        return;
    }
    int f = move_from(m);
    int t = move_to(m);
    out[0] = (char)('a' + sq_file(f));
    out[1] = (char)('1' + sq_rank(f));
    out[2] = (char)('a' + sq_file(t));
    out[3] = (char)('1' + sq_rank(t));
    if (move_is_promo(m)) {
        static const char promo_ch[4] = { 'n', 'b', 'r', 'q' };
        out[4] = promo_ch[move_flags(m) & 3u];
        out[5] = '\0';
    } else {
        out[4] = '\0';
    }
}

bool parse_uci_move(const Engine *e, const char *str, Move *out_move) {
    if (!str) return false;
    size_t len = strlen(str);
    if (len != 4 && len != 5) return false;
    if (str[0] < 'a' || str[0] > 'h' || str[1] < '1' || str[1] > '8' ||
        str[2] < 'a' || str[2] > 'h' || str[3] < '1' || str[3] > '8') {
        return false;
    }
    int from = sq_make(str[1] - '1', str[0] - 'a');
    int to   = sq_make(str[3] - '1', str[2] - 'a');
    uint8_t wanted_promo = PT_NONE;
    if (len == 5) {
        switch (str[4]) {
        case 'n': case 'N': wanted_promo = PT_KNIGHT; break;
        case 'b': case 'B': wanted_promo = PT_BISHOP; break;
        case 'r': case 'R': wanted_promo = PT_ROOK;   break;
        case 'q': case 'Q': wanted_promo = PT_QUEEN;  break;
        default: return false;
        }
    }

    Move legal[MAX_MOVES];
    int n = gen_legal_moves(e, legal);
    for (int i = 0; i < n; i++) {
        Move m = legal[i];
        if (move_from(m) != from || move_to(m) != to) continue;
        if (move_is_promo(m)) {
            if (wanted_promo == PT_NONE) {
                if (move_promo_pt(m) == PT_QUEEN) { *out_move = m; return true; }
            } else if (move_promo_pt(m) == wanted_promo) {
                *out_move = m;
                return true;
            }
        } else if (wanted_promo == PT_NONE) {
            *out_move = m;
            return true;
        }
    }
    return false;
}

void search_clear_all(Engine *e) {
    memset(e->countermove, 0, sizeof(e->countermove));
    memset(e->butterfly,   0, sizeof(e->butterfly));
    memset(e->cap_hist,    0, sizeof(e->cap_hist));
    memset(e->cont_hist,    0, sizeof(e->cont_hist));
    memset(e->follow_hist,  0, sizeof(e->follow_hist));
    memset(e->pawn_corr,    0, sizeof(e->pawn_corr));
    memset(e->nonpawn_corr, 0, sizeof(e->nonpawn_corr));
    memset(e->cont_corr,    0, sizeof(e->cont_corr));
    memset(e->follow_corr,  0, sizeof(e->follow_corr));
    memset(e->pawn_tt,      0, sizeof(e->pawn_tt));
    for (int i = 0; i < PLY_STACK_SIZE; i++) {
        e->stack[i].killer1       = MOVE_NONE;
        e->stack[i].killer2       = MOVE_NONE;
        e->stack[i].excluded_move = MOVE_NONE;
        e->stack[i].cur_move      = MOVE_NONE;
        e->stack[i].static_eval   = SCORE_NONE;
    }
    memset(e->pv_len, 0, sizeof(e->pv_len));
    e->root_pv_len = 0;
}

/* ---- Fast Countdown Abort Check ---- */
static inline bool check_abort_fast(Engine *e) {
    if (KS_UNLIKELY(e->abort_search)) return true;
    if (KS_LIKELY(--e->time_cnt > 0)) return false;
    e->time_cnt = (e->node_limit > 0 && e->node_limit < 2048) ? 64 : 2048;

    if (e->external_stop && atomic_load_explicit(e->external_stop, memory_order_acquire)) {
        e->abort_search = true;
        if (e->smp_stop) atomic_store_explicit(e->smp_stop, true, memory_order_release);
        return true;
    }
    if (e->smp_stop && atomic_load_explicit(e->smp_stop, memory_order_acquire)) {
        e->abort_search = true;
        return true;
    }
    if (e->thread_id == 0) {
        if (e->pondering && e->ponderhit_flag &&
            atomic_load_explicit(e->ponderhit_flag, memory_order_acquire)) {
            e->pondering = false;
            e->time_start_ms = now_ms();
        }
        if (e->cur_depth > 1) {
            if (e->node_limit > 0) {
                uint64_t total = e->shared_nodes
                    ? (atomic_load_explicit(e->shared_nodes, memory_order_relaxed) + e->nodes)
                    : e->nodes;
                if (total >= e->node_limit) {
                    e->abort_search = true;
                    if (e->smp_stop) atomic_store_explicit(e->smp_stop, true, memory_order_release);
                    return true;
                }
            }
            if (e->time_limited && !e->pondering) {
                int64_t elapsed = now_ms() - e->time_start_ms;
                if (elapsed >= e->hard_limit_ms) {
                    e->abort_search = true;
                    if (e->smp_stop) atomic_store_explicit(e->smp_stop, true, memory_order_release);
                    return true;
                }
            }
        }
    }
    return false;
}

static inline void update_pv(Engine *e, int ply, Move mv) {
    if (ply >= MAX_PLY) return;
    e->pv_table[ply][0] = mv;
    int clen = (ply + 1 < MAX_PLY) ? e->pv_len[ply + 1] : 0;
    if (clen > MAX_PLY - 1 - ply) clen = MAX_PLY - 1 - ply;
    for (int i = 0; i < clen; i++) {
        e->pv_table[ply][i + 1] = e->pv_table[ply + 1][i];
    }
    e->pv_len[ply] = (uint8_t)(clen + 1);
}

static inline void hist_gravity(int16_t *entry, int bonus) {
    int v = *entry;
    int abs_b = bonus < 0 ? -bonus : bonus;
    v += bonus - (v * abs_b) / 16384;
    if (v > 16000)  v = 16000;
    if (v < -16000) v = -16000;
    *entry = (int16_t)v;
}

/* Multi-table eval correction history (128 units = 1 cp, clamped +/-128 cp per table) */
static inline void corr_entry_update(int16_t *entry, int scaled, int weight) {
    int v = ((int)(*entry) * (256 - weight) + scaled * weight) / 256;
    if (v > 16384) v = 16384;
    else if (v < -16384) v = -16384;
    *entry = (int16_t)v;
}

static inline int16_t adjust_eval_corr(const Engine *e, int ply, int16_t raw_eval) {
    uint8_t us = e->stm;
    int corr = e->pawn_corr[us][e->pawn_hash & CORR_HIST_MASK]
             + (e->nonpawn_corr[us][WHITE][e->nonpawn_hash[WHITE] & NP_CORR_MASK]
              + e->nonpawn_corr[us][BLACK][e->nonpawn_hash[BLACK] & NP_CORR_MASK]) / 2;
    if (ply > 0) {
        const PlyState *prev = &e->stack[PLY_BASE + ply - 1];
        if (prev->cur_move != MOVE_NONE && prev->moved_pc != NO_PIECE) {
            corr += e->cont_corr[us][prev->moved_pc][move_to(prev->cur_move)] / 2;
        }
    }
    if (ply >= 2) {
        const PlyState *prev2 = &e->stack[PLY_BASE + ply - 2];
        if (prev2->cur_move != MOVE_NONE && prev2->moved_pc != NO_PIECE) {
            corr += e->follow_corr[us][prev2->moved_pc][move_to(prev2->cur_move)] / 2;
        }
    }
    int v = (int)raw_eval + corr / 128;
    if (v >= TB_SCORE_WIN - MAX_PLY) v = TB_SCORE_WIN - MAX_PLY - 1;
    else if (v <= TB_SCORE_LOSS + MAX_PLY) v = TB_SCORE_LOSS + MAX_PLY + 1;
    return (int16_t)v;
}

static inline void update_eval_corr(Engine *e, int ply, int depth, int diff) {
    uint8_t us = e->stm;
    int scaled = diff * 128;
    if (scaled > 16384) scaled = 16384;
    else if (scaled < -16384) scaled = -16384;
    int weight = (depth + 1 < 16) ? (depth + 1) : 16;
    corr_entry_update(&e->pawn_corr[us][e->pawn_hash & CORR_HIST_MASK], scaled, weight);
    corr_entry_update(&e->nonpawn_corr[us][WHITE][e->nonpawn_hash[WHITE] & NP_CORR_MASK], scaled, weight);
    corr_entry_update(&e->nonpawn_corr[us][BLACK][e->nonpawn_hash[BLACK] & NP_CORR_MASK], scaled, weight);
    if (ply > 0) {
        const PlyState *prev = &e->stack[PLY_BASE + ply - 1];
        if (prev->cur_move != MOVE_NONE && prev->moved_pc != NO_PIECE) {
            corr_entry_update(&e->cont_corr[us][prev->moved_pc][move_to(prev->cur_move)], scaled, weight);
        }
    }
    if (ply >= 2) {
        const PlyState *prev2 = &e->stack[PLY_BASE + ply - 2];
        if (prev2->cur_move != MOVE_NONE && prev2->moved_pc != NO_PIECE) {
            corr_entry_update(&e->follow_corr[us][prev2->moved_pc][move_to(prev2->cur_move)], scaled, weight);
        }
    }
}

static inline bool see_ge_zero(const Engine *e, Move mv) {
    return see_ge(e, mv, 0);
}

static inline int mvv_lva_score(const Engine *e, Move m) {
    uint8_t vpt = move_is_ep(m) ? PT_PAWN
                : (e->board[move_to(m)] != NO_PIECE ? pc_type(e->board[move_to(m)]) : PT_NONE);
    uint8_t apt = pc_type(e->board[move_from(m)]);
    int v = SEE_PIECE_VAL[vpt] * 10 - (SEE_PIECE_VAL[apt] / 10);
    if (move_is_promo(m)) {
        uint8_t ppt = move_promo_pt(m);
        v += (ppt == PT_QUEEN) ? 9000 : ((ppt == PT_KNIGHT) ? 3000 : 2000);
    }
    return v;
}

static inline Move pick_best_move(Move *moves, int32_t *scores, int start, int count) {
    int best_i = start;
    int32_t best_s = scores[start];
    for (int i = start + 1; i < count; i++) {
        if (scores[i] > best_s) {
            best_s = scores[i];
            best_i = i;
        }
    }
    if (best_i != start) {
        Move tm = moves[start]; moves[start] = moves[best_i]; moves[best_i] = tm;
        int32_t ts = scores[start]; scores[start] = scores[best_i]; scores[best_i] = ts;
    }
    return moves[start];
}

/* ---- Quiescence Search (TT + Stand-Pat + Delta + Pre-Make Bitboard SEE) ---- */
static int16_t qsearch(Engine *e, int ply, int16_t alpha, int16_t beta, bool in_check) {
    if (check_abort_fast(e)) return 0;
    if (ply + 1 > e->seldepth) e->seldepth = ply + 1;
    if (ply >= MAX_PLY - 1) return eval_position(e);

    if (e->halfmove_clock >= 100 || is_repetition(e, ply) || is_insufficient_material(e)) {
        return 0;
    }

    bool pv_node = (beta - alpha > 1);
    int16_t orig_alpha = alpha;

    TTProbeResult tte;
    Move tt_move = MOVE_NONE;
    bool tt_hit = tt_probe(e->tt, e->hash, ply, &tte);
    if (tt_hit) {
        tt_move = tte.move;
        if (!pv_node) {
            if (tte.bound == TT_EXACT) return tte.score;
            if (tte.bound == TT_LOWER && tte.score >= beta) return tte.score;
            if (tte.bound == TT_UPPER && tte.score <= alpha) return tte.score;
        }
    }

    int16_t raw_eval  = -SCORE_INF;
    int16_t stand_pat = -SCORE_INF;
    int16_t best_score = -SCORE_INF;
    if (!in_check) {
        raw_eval  = (tt_hit && tte.static_eval != TT_EVAL_NONE) ? tte.static_eval : eval_position(e);
        stand_pat = adjust_eval_corr(e, ply, raw_eval);
        best_score = stand_pat;
        if (stand_pat >= beta) return stand_pat;
        if (stand_pat > alpha) alpha = stand_pat;
    }

    Move *moves = &e->move_pool[ply * MAX_MOVES];
    int32_t *scores = &e->score_pool[ply * MAX_MOVES];
    int count = in_check ? gen_legal_moves(e, moves) : gen_captures(e, moves);
    Bitboard pinned = in_check ? 0 : pinned_pieces(e, e->stm);

    for (int i = 0; i < count; i++) {
        Move m = moves[i];
        if (tt_move != MOVE_NONE && m == tt_move) {
            scores[i] = 1000000;
        } else if (move_is_tactical(m)) {
            scores[i] = 500000 + mvv_lva_score(e, m);
        } else {
            scores[i] = e->butterfly[e->stm][move_from(m)][move_to(m)];
        }
    }

    Move best_move = MOVE_NONE;
    int legal_moves = 0;

    for (int i = 0; i < count; i++) {
        Move mv = pick_best_move(moves, scores, i, count);

        if (!in_check) {
            uint8_t vpt = move_is_ep(mv) ? PT_PAWN
                        : (e->board[move_to(mv)] != NO_PIECE ? pc_type(e->board[move_to(mv)]) : PT_NONE);
            int delta = SEE_PIECE_VAL[vpt] + (move_is_promo(mv) ? 800 : 0) + 180;
            if (stand_pat + delta < alpha && e->phase > 2) continue;

            if (!is_move_legal(e, mv, pinned)) continue;
            if (mv != tt_move && !see_ge_zero(e, mv)) continue;
        }

        legal_moves++;
        bool gchk = gives_check(e, mv);
        do_move(e, ply, mv);
        tt_prefetch(e->tt, e->hash);
        int16_t score = (int16_t)(-qsearch(e, ply + 1, (int16_t)(-beta), (int16_t)(-alpha), gchk));
        undo_move(e, ply, mv);

        if (e->abort_search) return 0;

        if (score > best_score) {
            best_score = score;
            best_move  = mv;
            if (score > alpha) {
                alpha = score;
                if (score >= beta) break;
            }
        }
    }

    if (in_check && legal_moves == 0) {
        return (int16_t)(-SCORE_MATE + ply);
    }

    uint8_t bound = (best_score >= beta) ? TT_LOWER : (best_score > orig_alpha ? TT_EXACT : TT_UPPER);
    tt_store(e->tt, e->hash, ply, in_check ? 0 : -1, bound, best_score,
             in_check ? TT_EVAL_NONE : raw_eval, best_move);
    return best_score;
}

/* ---- Main Alpha-Beta Search (PVS + LMR + SE/Multi-Cut + ProbCut + Adaptive NMP + Syzygy) ---- */
static int16_t negamax(Engine *e, int ply, int depth, int16_t alpha, int16_t beta,
                       bool in_check, bool allow_null, bool cutnode, int root_depth) {
    if (ply < MAX_PLY) e->pv_len[ply] = 0;
    if (check_abort_fast(e)) return 0;

    bool root_node = (ply == 0);
    bool pv_node   = (beta - alpha > 1);

    if (ply + 1 > e->seldepth) e->seldepth = ply + 1;

    if (in_check && ply < MAX_PLY - 4) depth++;

    if (depth <= 0 || ply >= MAX_PLY - 1) {
        return qsearch(e, ply, alpha, beta, in_check);
    }

    int p = PLY_BASE + ply;
    PlyState *st = &e->stack[p];
    Move excluded = st->excluded_move;
    bool is_excluded = (excluded != MOVE_NONE);

    if (!root_node) {
        if (e->halfmove_clock >= 100 || is_repetition(e, ply) || is_insufficient_material(e)) {
            return 0;
        }
        int16_t mate_lo = (int16_t)(-SCORE_MATE + ply);
        int16_t mate_hi = (int16_t)(SCORE_MATE - ply - 1);
        if (alpha < mate_lo) alpha = mate_lo;
        if (beta > mate_hi)  beta  = mate_hi;
        if (alpha >= beta) return alpha;
    }

    int16_t orig_alpha = alpha;

    /* 1. Transposition Table Probe */
    TTProbeResult tte;
    Move tt_move = MOVE_NONE;
    bool tt_hit = false;
    if (!is_excluded) {
        tt_hit = tt_probe(e->tt, e->hash, ply, &tte);
        if (tt_hit) {
            tt_move = tte.move;
            if (!pv_node && !root_node && tte.depth >= depth) {
                if (tte.bound == TT_EXACT) return tte.score;
                if (tte.bound == TT_LOWER && tte.score >= beta) return tte.score;
                if (tte.bound == TT_UPPER && tte.score <= alpha) return tte.score;
            }
        }
    }

    /* 1b. Syzygy WDL Probe (3-7 pieces, direct zero-conversion Bitboard pass-through) */
    if (!root_node && !is_excluded && e->opt_use_syzygy && syzygy_largest() > 0 &&
        e->halfmove_clock == 0 && e->castling == 0) {
        int pieces = bb_popcount(e->occ_all);
        int limit  = e->opt_syzygy_probe_limit;
        if (limit > (int)syzygy_largest()) limit = (int)syzygy_largest();
        if (pieces >= 3 && pieces <= limit) {
            /* Avoid disk I/O thrashing on large 6/7-piece tables at shallow leaf nodes */
            int min_depth = e->opt_syzygy_probe_depth;
            if (pieces >= 7 && min_depth < 10)     min_depth = 10;
            else if (pieces >= 6 && min_depth < 6) min_depth = 6;
            if (depth >= min_depth) {
                int16_t tb_score = 0;
                uint8_t tb_bound = TT_NONE;
                bool hit = syzygy_probe_wdl(e, ply, &tb_score, &tb_bound);
                /* Force immediate clock check so slow disk probes cannot overshoot hard_limit_ms */
                if (pieces >= 6 || hit) {
                    e->time_cnt = 1;
                }
                if (hit) {
                    e->tb_hits++;
                    int tb_depth = (depth + 6 < MAX_PLY - 4) ? (depth + 6) : (MAX_PLY - 4);
                    tt_store(e->tt, e->hash, ply, tb_depth, tb_bound, tb_score, TT_EVAL_NONE, MOVE_NONE);
                    if (tb_bound == TT_EXACT ||
                        (tb_bound == TT_LOWER && tb_score >= beta) ||
                        (tb_bound == TT_UPPER && tb_score <= alpha)) {
                        return tb_score;
                    }
                    if (pv_node) {
                        if (tb_bound == TT_LOWER && tb_score > alpha) alpha = tb_score;
                        else if (tb_bound == TT_UPPER && tb_score < beta) beta = tb_score;
                        if (alpha >= beta) return alpha;
                    }
                }
            }
        }
    }

    /* Static evaluation, correction history, TT-refined eval, & improving flag */
    int16_t raw_eval    = 0;
    int16_t static_eval = 0;
    int16_t eval = 0;
    bool improving = false;
    if (!in_check) {
        raw_eval    = (tt_hit && tte.static_eval != TT_EVAL_NONE) ? tte.static_eval : eval_position(e);
        static_eval = adjust_eval_corr(e, ply, raw_eval);
        st->static_eval = static_eval;
        eval = static_eval;
        if (tt_hit && tte.score < TB_SCORE_WIN - 100 && tte.score > TB_SCORE_LOSS + 100) {
            if (tte.bound == TT_EXACT ||
                (tte.bound == TT_LOWER && tte.score > eval) ||
                (tte.bound == TT_UPPER && tte.score < eval)) {
                eval = tte.score;
            }
        }
        improving = (ply >= 2 && e->stack[p - 2].static_eval != SCORE_NONE &&
                     static_eval > e->stack[p - 2].static_eval);
    } else {
        st->static_eval = SCORE_NONE;
    }

    /* 2. Reverse Futility Pruning (Static Null Move) */
    if (!pv_node && !in_check && !is_excluded && depth <= 7 &&
        beta < TB_SCORE_WIN - 100 && beta > TB_SCORE_LOSS + 100) {
        int margin = 75 * depth - (improving ? 20 : 0);
        if (eval - margin >= beta) {
            return (int16_t)(eval - margin);
        }
    }

    /* 3. Razoring */
    if (!pv_node && !in_check && !is_excluded && depth <= 2 && eval + 200 * depth <= alpha) {
        int16_t q = qsearch(e, ply, alpha, beta, false);
        if (q <= alpha) return q;
    }

    /* 4. Adaptive Null-Move Pruning (with endgame zugzwang verification at depth >= 12) */
    if (!pv_node && !in_check && !is_excluded && allow_null && depth >= 3 &&
        eval >= beta && e->non_pawn_mat[e->stm] > 0 && beta > TB_SCORE_LOSS + 100) {
        int r = 3 + depth / 4 + ((eval - beta) > 200 ? ((eval - beta) / 200) : 0);
        if (r >= depth) r = depth - 1;

        do_null_move(e, ply);
        tt_prefetch(e->tt, e->hash);
        int16_t nm_score = (int16_t)(-negamax(e, ply + 1, depth - 1 - r,
                                              (int16_t)(-beta), (int16_t)(-beta + 1),
                                              false, false, !cutnode, root_depth));
        undo_null_move(e, ply);

        if (e->abort_search) return 0;
        if (nm_score >= beta) {
            if (nm_score >= TB_SCORE_WIN - 100) nm_score = beta;
            if (depth < 12 || e->phase > 4) {
                return nm_score;
            }
            /* Endgame zugzwang verification search */
            int16_t v_score = negamax(e, ply, depth - 1 - r, (int16_t)(beta - 1), beta,
                                      false, false, false, root_depth);
            if (e->abort_search) return 0;
            if (v_score >= beta) return nm_score;
        }
    }

    /* 4b. ProbCut (shallow verification of winning captures at non-PV nodes) */
    if (!pv_node && !in_check && !is_excluded && depth >= 6 &&
        beta < TB_SCORE_WIN - 100 && beta > TB_SCORE_LOSS + 100) {
        int16_t pc_beta = (int16_t)(beta + 220);
        int pc_depth = depth - 4;
        if (!(tt_hit && tte.depth >= pc_depth && tte.score < pc_beta)) {
            if (tt_hit && tte.depth >= pc_depth && tte.bound != TT_UPPER && tte.score >= pc_beta) {
                return tte.score;
            }
            Move *pc_moves = &e->move_pool[ply * MAX_MOVES];
            int pc_cnt = gen_captures(e, pc_moves);
            Bitboard pc_pinned = pinned_pieces(e, e->stm);
            int see_thresh = (int)pc_beta - (int)static_eval;
            if (see_thresh < 100) see_thresh = 100;

            for (int i = 0; i < pc_cnt; i++) {
                Move pm = pc_moves[i];
                if (!is_move_legal(e, pm, pc_pinned)) continue;
                if (!see_ge(e, pm, see_thresh)) continue;
                bool gchk = gives_check(e, pm);
                do_move(e, ply, pm);
                tt_prefetch(e->tt, e->hash);
                int16_t pc_sc = (int16_t)(-qsearch(e, ply + 1, (int16_t)(-pc_beta),
                                                   (int16_t)(-pc_beta + 1), gchk));
                if (pc_sc >= pc_beta && !e->abort_search) {
                    pc_sc = (int16_t)(-negamax(e, ply + 1, pc_depth, (int16_t)(-pc_beta),
                                               (int16_t)(-pc_beta + 1), gchk, true, !cutnode, root_depth));
                }
                undo_move(e, ply, pm);
                if (e->abort_search) return 0;
                if (pc_sc >= pc_beta) {
                    tt_store(e->tt, e->hash, ply, pc_depth, TT_LOWER, pc_sc, raw_eval, pm);
                    return pc_sc;
                }
            }
        }
    }

    /* 5. Internal Iterative Reduction (IIR) */
    if (depth >= 4 && tt_move == MOVE_NONE && !in_check && !is_excluded) {
        depth--;
    }

    /* 6. Staged Move Picker (TT -> Good Caps -> Killers/CM -> Quiets -> Bad Caps) */
    int pool_slot = is_excluded ? (ply + MAX_PLY) : ply;
    Move *moves = &e->move_pool[pool_slot * MAX_MOVES];
    int32_t *scores = &e->score_pool[pool_slot * MAX_MOVES];
    Bitboard pinned = in_check ? 0 : pinned_pieces(e, e->stm);

    /* 1-ply countermove/cont_hist + 2-ply follow_hist context */
    Move prev_mv  = (ply > 0) ? e->stack[p - 1].cur_move : MOVE_NONE;
    uint8_t prev_pc = (prev_mv != MOVE_NONE) ? e->stack[p - 1].moved_pc : NO_PIECE;
    int prev_to   = (prev_mv != MOVE_NONE) ? move_to(prev_mv) : 0;
    Move cm_move  = (prev_mv != MOVE_NONE) ? e->countermove[move_from(prev_mv)][prev_to] : MOVE_NONE;

    Move prev2_mv   = (ply >= 2) ? e->stack[p - 2].cur_move : MOVE_NONE;
    uint8_t prev2_pc = (prev2_mv != MOVE_NONE) ? e->stack[p - 2].moved_pc : NO_PIECE;
    int prev2_to    = (prev2_mv != MOVE_NONE) ? move_to(prev2_mv) : 0;

    Move k1 = st->killer1;
    Move k2 = st->killer2;

    enum {
        MP_EVASIONS = 0,
        MP_TT,
        MP_GEN_CAP,
        MP_GOOD_CAP,
        MP_KILLER1,
        MP_KILLER2,
        MP_COUNTERMOVE,
        MP_GEN_QUIET,
        MP_QUIETS,
        MP_BAD_CAP,
        MP_DONE
    };
    int mp_stage = in_check ? MP_EVASIONS : MP_TT;
    int mp_idx   = 0;
    int mp_count = 0;
    int mp_bad   = 0;
    Move skip_k1 = MOVE_NONE, skip_k2 = MOVE_NONE, skip_cm = MOVE_NONE;

    if (in_check) {
        mp_count = gen_legal_moves(e, moves);
        for (int i = 0; i < mp_count; i++) {
            Move m = moves[i];
            if (tt_move != MOVE_NONE && m == tt_move) {
                scores[i] = 2000000;
            } else if (move_is_tactical(m)) {
                bool good_see = see_ge_zero(e, m);
                int mvvlva = mvv_lva_score(e, m);
                uint8_t vpt = move_is_ep(m) ? PT_PAWN
                            : (e->board[move_to(m)] != NO_PIECE ? pc_type(e->board[move_to(m)]) : PT_PAWN);
                int ch = e->cap_hist[e->board[move_from(m)]][move_to(m)][vpt];
                scores[i] = (good_see ? 1000000 : -200000) + mvvlva + ch;
            } else if (m == k1) {
                scores[i] = 900000;
            } else if (m == k2) {
                scores[i] = 890000;
            } else if (m == cm_move && cm_move != MOVE_NONE) {
                scores[i] = 880000;
            } else {
                int mf = move_from(m), mt = move_to(m);
                int h = e->butterfly[e->stm][mf][mt];
                if (prev_pc != NO_PIECE)  h += e->cont_hist[prev_pc][prev_to][mt];
                if (prev2_pc != NO_PIECE) h += e->follow_hist[prev2_pc][prev2_to][mt] / 2;
                scores[i] = h;
            }
        }
    }

    Move quiet_tried[64];
    int quiet_tried_cnt = 0;
    Move cap_tried[32];
    int cap_tried_cnt = 0;

    int16_t best_score = -SCORE_INF;
    Move best_move = MOVE_NONE;
    int legal_moves = 0;
    int quiet_moves = 0;

    bool tt_capture = (tt_move != MOVE_NONE && move_is_tactical(tt_move));

    for (;;) {
        Move mv = MOVE_NONE;
        int32_t m_order_score = 0;

        while (mv == MOVE_NONE && mp_stage != MP_DONE) {
            switch (mp_stage) {
                case MP_EVASIONS:
                    if (mp_idx < mp_count) {
                        mv = pick_best_move(moves, scores, mp_idx, mp_count);
                        m_order_score = scores[mp_idx++];
                    } else {
                        mp_stage = MP_DONE;
                    }
                    break;
                case MP_TT:
                    mp_stage = MP_GEN_CAP;
                    if (tt_move != MOVE_NONE && is_move_pseudo_legal(e, tt_move)) {
                        mv = tt_move;
                        m_order_score = 2000000;
                    }
                    break;
                case MP_GEN_CAP: {
                    int n_cap = gen_captures(e, moves);
                    int n_good = 0;
                    for (int ci = 0; ci < n_cap; ci++) {
                        Move m = moves[ci];
                        if (m == tt_move) continue;
                        bool good_see = see_ge_zero(e, m);
                        int mvvlva = mvv_lva_score(e, m);
                        uint8_t vpt = move_is_ep(m) ? PT_PAWN
                                    : (e->board[move_to(m)] != NO_PIECE ? pc_type(e->board[move_to(m)]) : PT_PAWN);
                        int ch = e->cap_hist[e->board[move_from(m)]][move_to(m)][vpt];
                        if (good_see) {
                            moves[n_good]  = m;
                            scores[n_good] = 1000000 + mvvlva + ch;
                            n_good++;
                        } else {
                            int bidx = MAX_MOVES - 1 - mp_bad;
                            moves[bidx]  = m;
                            scores[bidx] = -200000 + mvvlva + ch;
                            mp_bad++;
                        }
                    }
                    mp_idx   = 0;
                    mp_count = n_good;
                    mp_stage = MP_GOOD_CAP;
                    break;
                }
                case MP_GOOD_CAP:
                    if (mp_idx < mp_count) {
                        mv = pick_best_move(moves, scores, mp_idx, mp_count);
                        m_order_score = scores[mp_idx++];
                    } else {
                        mp_stage = MP_KILLER1;
                    }
                    break;
                case MP_KILLER1:
                    mp_stage = MP_KILLER2;
                    if (k1 != MOVE_NONE && k1 != tt_move && !move_is_tactical(k1) &&
                        is_move_pseudo_legal(e, k1)) {
                        skip_k1 = k1;
                        mv = k1;
                        m_order_score = 900000;
                    }
                    break;
                case MP_KILLER2:
                    mp_stage = MP_COUNTERMOVE;
                    if (k2 != MOVE_NONE && k2 != tt_move && k2 != k1 && !move_is_tactical(k2) &&
                        is_move_pseudo_legal(e, k2)) {
                        skip_k2 = k2;
                        mv = k2;
                        m_order_score = 890000;
                    }
                    break;
                case MP_COUNTERMOVE:
                    mp_stage = MP_GEN_QUIET;
                    if (cm_move != MOVE_NONE && cm_move != tt_move && cm_move != k1 && cm_move != k2 &&
                        !move_is_tactical(cm_move) && is_move_pseudo_legal(e, cm_move)) {
                        skip_cm = cm_move;
                        mv = cm_move;
                        m_order_score = 880000;
                    }
                    break;
                case MP_GEN_QUIET: {
                    int n_q = gen_quiets(e, moves);
                    int kept = 0;
                    for (int qi = 0; qi < n_q; qi++) {
                        Move m = moves[qi];
                        if (m == tt_move || m == skip_k1 || m == skip_k2 || m == skip_cm) continue;
                        int mf = move_from(m), mt = move_to(m);
                        int h = e->butterfly[e->stm][mf][mt];
                        if (prev_pc != NO_PIECE)  h += e->cont_hist[prev_pc][prev_to][mt];
                        if (prev2_pc != NO_PIECE) h += e->follow_hist[prev2_pc][prev2_to][mt] / 2;
                        moves[kept]  = m;
                        scores[kept] = h;
                        kept++;
                    }
                    mp_idx   = 0;
                    mp_count = kept;
                    mp_stage = MP_QUIETS;
                    break;
                }
                case MP_QUIETS:
                    if (mp_idx < mp_count) {
                        mv = pick_best_move(moves, scores, mp_idx, mp_count);
                        m_order_score = scores[mp_idx++];
                    } else {
                        mp_idx   = MAX_MOVES - mp_bad;
                        mp_count = MAX_MOVES;
                        mp_stage = MP_BAD_CAP;
                    }
                    break;
                case MP_BAD_CAP:
                    if (mp_idx < mp_count) {
                        mv = pick_best_move(moves, scores, mp_idx, mp_count);
                        m_order_score = scores[mp_idx++];
                    } else {
                        mp_stage = MP_DONE;
                    }
                    break;
                default:
                    mp_stage = MP_DONE;
                    break;
            }
        }
        if (mv == MOVE_NONE) break;

        if (is_excluded && mv == excluded) continue;
        if (!in_check && !is_move_legal(e, mv, pinned)) continue;

        bool tactical  = move_is_tactical(mv);
        bool is_killer = (!tactical && (mv == k1 || mv == k2));
        bool gchk      = gives_check(e, mv);

        /* Lazy quiet history score (live values, only computed when needed for pruning or LMR!) */
        int quiet_hist = 0;
        bool have_quiet_hist = false;

        /* Pre-make shallow pruning (NEVER prune checking moves!) */
        if (!root_node && !in_check && !gchk && legal_moves > 0 && best_score > -SCORE_MATE_IN_MAX) {
            if (!tactical) {
                if (!pv_node && depth <= 4 && quiet_moves >= (3 + depth * depth) / (improving ? 1 : 2)) {
                    continue;
                }
                if (!pv_node && depth <= 4 && !is_killer && eval + 120 * depth <= alpha) {
                    continue;
                }
                if (!pv_node && depth <= 3 && !is_killer) {
                    int mf = move_from(mv), mt = move_to(mv);
                    quiet_hist = e->butterfly[e->stm][mf][mt];
                    if (prev_pc != NO_PIECE)  quiet_hist += e->cont_hist[prev_pc][prev_to][mt];
                    if (prev2_pc != NO_PIECE) quiet_hist += e->follow_hist[prev2_pc][prev2_to][mt] / 2;
                    have_quiet_hist = true;
                    if (quiet_hist < -2500 * depth) {
                        continue;
                    }
                }
                if (depth <= 5 && !is_killer && !see_ge(e, mv, -25 * depth * depth)) {
                    continue;
                }
            } else {
                if (!pv_node && depth <= 6 && m_order_score < 0 && !see_ge(e, mv, -60 * depth)) {
                    continue;
                }
            }
        }

        /* 6b. Singular Extensions, Double Extension, Multi-Cut & Passed-Pawn 7th-Rank Extension */
        int extension = 0;
        if (!root_node && !in_check && !is_excluded && depth >= 8 &&
            ply < root_depth * 2 && ply < MAX_PLY - 8 &&
            tt_hit && mv == tt_move &&
            tte.depth >= depth - 3 && tte.bound != TT_UPPER &&
            tte.score < TB_SCORE_WIN - 100 && tte.score > TB_SCORE_LOSS + 100) {
            int32_t sb = (int32_t)tte.score - 3 * depth;
            if (sb < -SCORE_MATE_IN_MAX + 1) sb = -SCORE_MATE_IN_MAX + 1;
            int16_t s_beta = (int16_t)sb;
            int s_depth = (depth - 1) / 2;

            st->excluded_move = mv;
            int16_t s_score = negamax(e, ply, s_depth, (int16_t)(s_beta - 1), s_beta,
                                      in_check, true, cutnode, root_depth);
            st->excluded_move = MOVE_NONE;

            if (e->abort_search) return 0;
            if (s_score < s_beta) {
                extension = (!pv_node && s_score < s_beta - 35) ? 2 : 1;
            } else if (s_beta >= beta) {
                return s_beta; /* Multi-Cut */
            }
        } else if (!root_node && ply < root_depth * 2 && ply < MAX_PLY - 8 &&
                   pc_type(e->board[move_from(mv)]) == PT_PAWN) {
            int to_r = sq_rank(move_to(mv));
            if ((e->stm == WHITE && to_r == 6) || (e->stm == BLACK && to_r == 1)) {
                extension = 1;
            }
        }

        uint64_t root_nodes_before = root_node ? e->nodes : 0;

        do_move(e, ply, mv);
        tt_prefetch(e->tt, e->hash);
        legal_moves++;
        if (!tactical) quiet_moves++;

        int16_t score;
        int new_depth = depth - 1 + extension;
        if (new_depth < 0) new_depth = 0;

        /* 7. Principal Variation Search (PVS) + Cutnode-Aware Late Move Reductions (LMR) */
        if (legal_moves == 1) {
            score = (int16_t)(-negamax(e, ply + 1, new_depth,
                                       (int16_t)(-beta), (int16_t)(-alpha),
                                       gchk, true, pv_node ? false : !cutnode, root_depth));
        } else {
            int red = 0;
            if (depth >= 3 && legal_moves >= 3 && (!tactical || m_order_score < 0)) {
                int dd = depth < MAX_PLY - 1 ? depth : MAX_PLY - 1;
                int mm = legal_moves < 63 ? legal_moves : 63;
                red = LMR_TABLE[dd][mm];
                if (pv_node) red--;
                if (cutnode) red++;
                if (!improving) red++;
                if (tt_capture && !tactical) red++;
                if (is_killer || gchk) red--;
                if (!tactical) {
                    if (!have_quiet_hist) {
                        int mf = move_from(mv), mt = move_to(mv);
                        quiet_hist = e->butterfly[e->stm ^ 1u][mf][mt];
                        if (prev_pc != NO_PIECE)  quiet_hist += e->cont_hist[prev_pc][prev_to][mt];
                        if (prev2_pc != NO_PIECE) quiet_hist += e->follow_hist[prev2_pc][prev2_to][mt] / 2;
                        have_quiet_hist = true;
                    }
                    red -= quiet_hist / 5500;
                }
                if (red < 0) red = 0;
                if (red >= new_depth) red = new_depth - 1;
            }

            score = (int16_t)(-negamax(e, ply + 1, new_depth - red,
                                       (int16_t)(-alpha - 1), (int16_t)(-alpha),
                                       gchk, true, true, root_depth));

            if (score > alpha && red > 0 && !e->abort_search) {
                int research_d = new_depth;
                if (score > best_score + 60 + 2 * new_depth) research_d++;
                else if (score < best_score + new_depth && research_d > 1) research_d--;
                score = (int16_t)(-negamax(e, ply + 1, research_d,
                                           (int16_t)(-alpha - 1), (int16_t)(-alpha),
                                           gchk, true, !cutnode, root_depth));
            }
            if (score > alpha && score < beta && pv_node && !e->abort_search) {
                score = (int16_t)(-negamax(e, ply + 1, new_depth,
                                           (int16_t)(-beta), (int16_t)(-alpha),
                                           gchk, true, false, root_depth));
            }
        }

        undo_move(e, ply, mv);
        if (e->abort_search) return 0;

        if (root_node && e->thread_id == 0) {
            uint64_t spent = e->nodes - root_nodes_before;
            for (int r = 0; r < e->root_move_count; r++) {
                if (e->root_moves[r] == mv) {
                    e->root_move_nodes[r] += spent;
                    break;
                }
            }
        }

        if (score > best_score) {
            best_score = score;
            best_move  = mv;

            if (score > alpha) {
                alpha = score;
                if (pv_node) update_pv(e, ply, mv);

                if (score >= beta) {
                    int bonus = depth * depth * 16;
                    if (bonus > 2000) bonus = 2000;

                    if (!tactical) {
                        if (mv != st->killer1) {
                            st->killer2 = st->killer1;
                            st->killer1 = mv;
                        }
                        if (prev_mv != MOVE_NONE) {
                            e->countermove[move_from(prev_mv)][prev_to] = mv;
                        }
                        int mf = move_from(mv), mt = move_to(mv);
                        hist_gravity(&e->butterfly[e->stm][mf][mt], bonus);
                        if (prev_pc != NO_PIECE)  hist_gravity(&e->cont_hist[prev_pc][prev_to][mt], bonus);
                        if (prev2_pc != NO_PIECE) hist_gravity(&e->follow_hist[prev2_pc][prev2_to][mt], bonus);

                        for (int q = 0; q < quiet_tried_cnt; q++) {
                            Move qm = quiet_tried[q];
                            int qf = move_from(qm), qt = move_to(qm);
                            hist_gravity(&e->butterfly[e->stm][qf][qt], -bonus);
                            if (prev_pc != NO_PIECE)  hist_gravity(&e->cont_hist[prev_pc][prev_to][qt], -bonus);
                            if (prev2_pc != NO_PIECE) hist_gravity(&e->follow_hist[prev2_pc][prev2_to][qt], -bonus);
                        }
                    } else {
                        uint8_t vpt = move_is_ep(mv) ? PT_PAWN
                                    : (e->board[move_to(mv)] != NO_PIECE ? pc_type(e->board[move_to(mv)]) : PT_PAWN);
                        hist_gravity(&e->cap_hist[e->board[move_from(mv)]][move_to(mv)][vpt], bonus);
                        for (int ci = 0; ci < cap_tried_cnt; ci++) {
                            Move cm = cap_tried[ci];
                            uint8_t cv = move_is_ep(cm) ? PT_PAWN
                                       : (e->board[move_to(cm)] != NO_PIECE ? pc_type(e->board[move_to(cm)]) : PT_PAWN);
                            hist_gravity(&e->cap_hist[e->board[move_from(cm)]][move_to(cm)][cv], -bonus);
                        }
                    }
                    break;
                }
            }
        }

        if (!tactical && quiet_tried_cnt < 64) quiet_tried[quiet_tried_cnt++] = mv;
        else if (tactical && cap_tried_cnt < 32) cap_tried[cap_tried_cnt++] = mv;
    }

    if (legal_moves == 0) {
        if (is_excluded) return orig_alpha;
        return in_check ? (int16_t)(-SCORE_MATE + ply) : 0;
    }

    if (!is_excluded) {
        uint8_t bound = (best_score >= beta) ? TT_LOWER : (best_score > orig_alpha ? TT_EXACT : TT_UPPER);
        if (!in_check &&
            (best_move == MOVE_NONE || !move_is_tactical(best_move)) &&
            best_score < TB_SCORE_WIN - 100 && best_score > TB_SCORE_LOSS + 100 &&
            !(bound == TT_LOWER && best_score <= static_eval) &&
            !(bound == TT_UPPER && best_score >= static_eval)) {
            update_eval_corr(e, ply, depth, (int)best_score - (int)static_eval);
        }
        tt_store(e->tt, e->hash, ply, depth, bound, best_score,
                 in_check ? TT_EVAL_NONE : raw_eval, best_move);
    }
    return best_score;
}

/* ---- Lazy SMP Worker & Iterative Deepening ---- */
static void *smp_worker_entry(void *arg) {
    Engine *w = (Engine *)arg;
    bool in_check = is_square_attacked(w, w->king_sq[w->stm], w->stm ^ 1u);
    int max_d = (w->max_depth > 0 && w->max_depth < MAX_PLY - 4) ? w->max_depth : (MAX_PLY - 4);
    int16_t prev_score = 0;

    for (int depth = 1 + (w->thread_id & 1); depth <= max_d; depth++) {
        if (w->abort_search) break;
        if (w->thread_id > 0 && depth > 3 && ((depth + w->thread_id) % 4 == 0)) continue;

        int16_t alpha = -SCORE_INF, beta = SCORE_INF;
        int16_t delta = 25;
        if (depth >= 4 && prev_score > -SCORE_MATE_IN_MAX && prev_score < SCORE_MATE_IN_MAX) {
            alpha = (int16_t)(prev_score - delta);
            beta  = (int16_t)(prev_score + delta);
        }

        int16_t score = 0;
        for (;;) {
            score = negamax(w, 0, depth, alpha, beta, in_check, true, false, depth);
            if (w->abort_search) break;
            if (score <= alpha) {
                beta  = (int16_t)((alpha + beta) / 2);
                alpha = (delta >= 400) ? -SCORE_INF : (int16_t)(score - delta);
                delta = (int16_t)(delta * 2);
            } else if (score >= beta) {
                beta  = (delta >= 400) ? SCORE_INF : (int16_t)(score + delta);
                delta = (int16_t)(delta * 2);
            } else {
                break;
            }
        }
        if (w->abort_search) break;
        prev_score = score;
        if (w->shared_nodes) {
            atomic_fetch_add_explicit(w->shared_nodes, w->nodes, memory_order_relaxed);
            w->nodes = 0;
        }
        if (w->shared_tb_hits && w->tb_hits > 0) {
            atomic_fetch_add_explicit(w->shared_tb_hits, w->tb_hits, memory_order_relaxed);
            w->tb_hits = 0;
        }
    }
    if (w->shared_nodes && w->nodes > 0) {
        atomic_fetch_add_explicit(w->shared_nodes, w->nodes, memory_order_relaxed);
        w->nodes = 0;
    }
    if (w->shared_tb_hits && w->tb_hits > 0) {
        atomic_fetch_add_explicit(w->shared_tb_hits, w->tb_hits, memory_order_relaxed);
        w->tb_hits = 0;
    }
    return nullptr;
}

/* ---- UCI_LimitStrength / UCI_Elo Calibration & Root Move Selection ---- */

static uint64_t elo_xorshift64(uint64_t *state) {
    uint64_t x = *state;
    if (x == 0) x = UINT64_C(0x9E3779B97F4A7C15);
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * UINT64_C(0x2545F4914F6CDD1D);
}

/* Smooth bell-shaped zero-mean noise with standard deviation ~sigma_cp (Irwin-Hall N=4) */
static int elo_gauss_noise(uint64_t *state, int sigma_cp) {
    if (sigma_cp <= 0) return 0;
    int64_t sum = 0;
    for (int i = 0; i < 4; i++) {
        uint64_t r = elo_xorshift64(state);
        int64_t u = (int64_t)(r & 2047u) - 1024; /* uniform in [-1024, 1023] */
        sum += u;
    }
    return (int)((sum * (int64_t)sigma_cp) / 1182);
}

static void elo_strength_params(int elo, uint64_t *out_nodes, int *out_max_depth,
                                int *out_sigma_cp, int *out_max_drop_cp, int *out_cand_depth) {
    if (elo < KS_UCI_ELO_MIN) elo = KS_UCI_ELO_MIN;
    if (elo > KS_UCI_ELO_MAX) elo = KS_UCI_ELO_MAX;

    if (elo >= KS_UCI_ELO_MAX) {
        *out_nodes       = 0;
        *out_max_depth   = 0;
        *out_sigma_cp    = 0;
        *out_max_drop_cp = 0;
        *out_cand_depth  = 0;
        return;
    }

    /* Hardware-independent exponential node budget (calibrated vs Stockfish UCI_Elo) */
    double n = 80.0 * pow(2.0, (double)(elo - KS_UCI_ELO_MIN) / 150.0);
    *out_nodes = (uint64_t)n;
    if (*out_nodes < 80) *out_nodes = 80;

    /* Shallow depth cap for lower ratings to prevent deep tactical spikes in quiet endgames */
    if (elo < 1200)      *out_max_depth = 2;
    else if (elo < 1500) *out_max_depth = 3;
    else if (elo < 1800) *out_max_depth = 5;
    else if (elo < 2100) *out_max_depth = 7;
    else if (elo < 2400) *out_max_depth = 10;
    else if (elo < 2700) *out_max_depth = 14;
    else                 *out_max_depth = 0;

    /* Root move selection noise over top-K candidates (centipawn std dev) */
    if (elo >= 2900) {
        *out_sigma_cp    = 0;
        *out_max_drop_cp = 0;
        *out_cand_depth  = 0;
    } else {
        double t = (double)(2900 - elo) / (double)(2900 - KS_UCI_ELO_MIN);
        int sigma = (int)(135.0 * t * t + 25.0 * t);
        if (sigma < 1) sigma = 1;
        *out_sigma_cp = sigma;

        int max_drop = sigma * 3 + 30;
        if (max_drop > 800) max_drop = 800;
        *out_max_drop_cp = max_drop;
        *out_cand_depth  = (elo <= 2200) ? 4 : 6;
    }
}

static Move elo_pick_root_move(Engine *e, Move best_move, int16_t best_score,
                               int completed_depth, int elo,
                               int sigma_cp, int max_drop_cp, int cand_depth_cap,
                               int16_t *out_score) {
    *out_score = best_score;
    if (sigma_cp <= 0 || e->root_move_count <= 1) return best_move;
    /* Preserve mate-in-1 at >= 1200 Elo, and any forced mate at >= 1800 Elo */
    if (best_score >= SCORE_MATE - 1 && elo >= 1200) return best_move;
    if (best_score >= SCORE_MATE_IN_MAX && elo >= 1800) return best_move;

    int cand_depth = completed_depth;
    if (cand_depth > cand_depth_cap) cand_depth = cand_depth_cap;
    if (cand_depth < 1) cand_depth = 1;

    uint64_t saved_node_limit = e->node_limit;
    bool     saved_abort      = e->abort_search;
    int      saved_cur_depth  = e->cur_depth;
    e->node_limit   = 0;
    e->abort_search = false;
    e->cur_depth    = 2;
    e->time_cnt     = 2048;

    Move    cands[MAX_MOVES];
    int16_t cscores[MAX_MOVES];
    int     ncands = 0;

    cands[ncands]   = best_move;
    cscores[ncands] = best_score;
    ncands++;

    int32_t low_bound = (int32_t)best_score - (int32_t)max_drop_cp;
    if (low_bound < -SCORE_INF + 100) low_bound = -SCORE_INF + 100;
    int32_t alpha_w = low_bound - 30;
    if (alpha_w < -SCORE_INF + 50) alpha_w = -SCORE_INF + 50;
    int32_t beta_w = (int32_t)best_score + 50;
    if (beta_w > SCORE_INF - 50) beta_w = SCORE_INF - 50;

    for (int i = 0; i < e->root_move_count; i++) {
        Move mv = e->root_moves[i];
        if (mv == best_move) continue;

        do_move(e, 0, mv);
        bool gchk = is_square_attacked(e, e->king_sq[e->stm], e->stm ^ 1u);
        int16_t sc;
        if (cand_depth <= 1) {
            sc = (int16_t)(-qsearch(e, 1, (int16_t)(-beta_w), (int16_t)(-alpha_w), gchk));
        } else {
            sc = (int16_t)(-negamax(e, 1, cand_depth - 1,
                                    (int16_t)(-beta_w), (int16_t)(-alpha_w),
                                    gchk, true, false, cand_depth));
        }
        undo_move(e, 0, mv);

        if (e->abort_search) break;
        if (sc >= (int16_t)low_bound) {
            cands[ncands]   = mv;
            cscores[ncands] = sc;
            ncands++;
        }
    }

    e->node_limit   = saved_node_limit;
    e->abort_search = saved_abort;
    e->cur_depth    = saved_cur_depth;

    if (ncands <= 1) return best_move;

    /* Sort candidates by score descending and restrict to top-K (like MultiPV=4) */
    for (int i = 1; i < ncands; i++) {
        Move    km = cands[i];
        int16_t ks = cscores[i];
        int j = i - 1;
        while (j >= 0 && cscores[j] < ks) {
            cands[j + 1]   = cands[j];
            cscores[j + 1] = cscores[j];
            j--;
        }
        cands[j + 1]   = km;
        cscores[j + 1] = ks;
    }

    int max_k = (elo < 1300) ? 6 : 4;
    int top_k = (ncands < max_k) ? ncands : max_k;

    static _Atomic uint64_t g_elo_rng_seq = 0;
    uint64_t seq = atomic_fetch_add_explicit(&g_elo_rng_seq, 1, memory_order_relaxed);
    uint64_t rng = e->hash ^ ((uint64_t)now_ms() * UINT64_C(0x517CC1B727220A95))
                 ^ (e->nodes * UINT64_C(0x9E3779B97F4A7C15))
                 ^ (seq * UINT64_C(0xBF58476D1CE4E5B9));

    Move    picked       = cands[0];
    int16_t picked_score = cscores[0];
    int32_t best_noisy   = -1000000;

    for (int i = 0; i < top_k; i++) {
        int32_t base = (int32_t)cscores[i];
        if (base > 1500)  base = 1500;
        if (base < -1500) base = -1500;
        int32_t noisy = base + (int32_t)elo_gauss_noise(&rng, sigma_cp);
        if (noisy > best_noisy) {
            best_noisy   = noisy;
            picked       = cands[i];
            picked_score = cscores[i];
        }
    }

    *out_score = picked_score;
    return picked;
}

Move search_best_move(Engine *e) {
    ks_call_once(&LMR_ONCE, init_lmr_table);
    bitboard_init();
    endgame_init();

    uint64_t orig_node_limit = e->node_limit;
    int      orig_max_depth  = e->max_depth;

    bool     limit_active = e->opt_limit_strength && e->opt_uci_elo < KS_UCI_ELO_MAX;
    uint64_t elo_nodes    = 0;
    int      elo_max_d    = 0;
    int      elo_sigma    = 0;
    int      elo_max_drop = 0;
    int      elo_cand_d   = 0;

    if (limit_active) {
        elo_strength_params(e->opt_uci_elo, &elo_nodes, &elo_max_d,
                            &elo_sigma, &elo_max_drop, &elo_cand_d);
        if (elo_nodes > 0 && (e->node_limit == 0 || elo_nodes < e->node_limit)) {
            e->node_limit = elo_nodes;
        }
        if (elo_max_d > 0 && (e->max_depth == 0 || elo_max_d < e->max_depth)) {
            e->max_depth = elo_max_d;
        }
    }

    e->nodes         = 0;
    e->tb_hits       = 0;
    e->seldepth      = 0;
    e->cur_depth     = 1;
    e->abort_search  = false;
    e->time_cnt      = (e->node_limit > 0 && e->node_limit < 2048) ? (int)e->node_limit : 2048;
    e->root_pv_len   = 0;
    e->best_score    = 0;
    e->start_time_ms = now_ms();
    e->time_start_ms = e->start_time_ms;
    if (e->pondering && e->ponderhit_flag &&
        atomic_load_explicit(e->ponderhit_flag, memory_order_acquire)) {
        e->pondering = false;
    }
    memset(e->root_move_nodes, 0, sizeof(e->root_move_nodes));
    for (int i = 0; i < PLY_STACK_SIZE; i++) {
        e->stack[i].excluded_move = MOVE_NONE;
    }

    /* 1. Opening book probe (capped ply when UCI_LimitStrength is active) */
    bool allow_book = !limit_active ||
                      e->game_ply < (2 + (e->opt_uci_elo - KS_UCI_ELO_MIN) / 120);
    Move book_mv = MOVE_NONE;
    if (!e->pondering && allow_book && book_probe(e, &book_mv)) {
        e->node_limit = orig_node_limit;
        e->max_depth  = orig_max_depth;
        return book_mv;
    }

    /* 2. Generate legal root moves */
    e->root_move_count = gen_legal_moves(e, e->root_moves);
    if (e->root_move_count == 0) {
        e->node_limit = orig_node_limit;
        e->max_depth  = orig_max_depth;
        return MOVE_NONE;
    }

    /* 2b. Felicity Root DTM probe (optional, exact shortest-mate when <= 5 pieces and 50-move safe) */
    bool allow_tb_root = !limit_active || e->opt_uci_elo >= 2600;
    if (!e->pondering && allow_tb_root && e->opt_use_felicity && e->opt_felicity_root_probe &&
        felicity_num_tables() > 0 &&
        e->castling == 0 && bb_popcount(e->occ_all) <= 5) {
        char fen[128];
        board_to_fen(e, fen, sizeof(fen));
        FelicityResult fr;
        if (felicity_probe(fen, e->halfmove_clock, false, &fr) &&
            fr.valid && fr.fifty_safe && fr.best_move[0] != '\0') {
            Move fm = MOVE_NONE;
            if (parse_uci_move(e, fr.best_move, &fm)) {
                int16_t fsc = 0;
                if (fr.wdl > 0)      fsc = (int16_t)(SCORE_MATE - fr.dtm_plies);
                else if (fr.wdl < 0) fsc = (int16_t)-(SCORE_MATE - fr.dtm_plies);
                e->tb_hits     = 1;
                e->nodes       = 1;
                e->seldepth    = (fr.dtm_plies > 0) ? fr.dtm_plies : 1;
                e->best_score  = fsc;
                e->root_pv[0]  = fm;
                e->root_pv_len = 1;
                if (!e->silent) {
                    uci_report_pv(e, 1, fsc, 1, 1, e->tt ? tt_hashfull(e->tt) : 0);
                }
                e->node_limit = orig_node_limit;
                e->max_depth  = orig_max_depth;
                return fm;
            }
        }
    }

    /* 3. Syzygy Root DTZ probe (instant optimal move when tablebases loaded) */
    if (!e->pondering && allow_tb_root && e->opt_use_syzygy && syzygy_largest() > 0) {
        Move tb_mv = MOVE_NONE;
        int16_t tb_sc = 0;
        int tb_dtz = 0;
        if (syzygy_probe_root(e, &tb_mv, &tb_sc, &tb_dtz)) {
            e->tb_hits     = 1;
            e->nodes       = 1;
            e->seldepth    = 1;
            e->best_score  = tb_sc;
            e->root_pv[0]  = tb_mv;
            e->root_pv_len = 1;
            if (!e->silent) {
                uci_report_pv(e, 1, tb_sc, 1, 1, e->tt ? tt_hashfull(e->tt) : 0);
            }
            e->node_limit = orig_node_limit;
            e->max_depth  = orig_max_depth;
            return tb_mv;
        }
    }

    Move best_move = e->root_moves[0];
    e->root_pv[0]  = best_move;
    e->root_pv_len = 1;

    if (e->tt) tt_new_search(e->tt);

    /* 4. Spawn Lazy SMP workers (skip thread spawn overhead on ultra-short <50ms moves or LimitStrength!) */
    int n_threads = (e->opt_threads > 1) ? e->opt_threads : 1;
    if (n_threads > MAX_THREADS) n_threads = MAX_THREADS;
    if (limit_active) n_threads = 1;
    if (e->root_move_count == 1 && !e->pondering) n_threads = 1;
    if (e->time_limited && !e->pondering && e->hard_limit_ms < 50) n_threads = 1;

    _Atomic bool smp_stop = false;
    _Atomic uint64_t helper_nodes = 0;
    _Atomic uint64_t helper_tb_hits = 0;
    e->smp_stop       = &smp_stop;
    e->shared_nodes   = &helper_nodes;
    e->shared_tb_hits = &helper_tb_hits;

    Engine **workers  = nullptr;
    ks_thread_t *tids = nullptr;
    int spawned       = 0;

    if (n_threads > 1) {
        workers = calloc((size_t)(n_threads - 1), sizeof(Engine *));
        tids    = calloc((size_t)(n_threads - 1), sizeof(ks_thread_t));
        if (workers && tids) {
            for (int t = 1; t < n_threads; t++) {
                Engine *w = (Engine *)ks_aligned_alloc(64, sizeof(Engine));
                if (!w) continue;
                *w = *e;
                w->thread_id      = t;
                w->num_threads    = n_threads;
                w->silent         = true;
                w->time_limited   = false;
                w->external_stop  = e->external_stop;
                w->smp_stop       = &smp_stop;
                w->shared_nodes   = &helper_nodes;
                w->shared_tb_hits = &helper_tb_hits;
                w->nodes          = 0;
                w->tb_hits        = 0;
                w->time_cnt       = 2048;
                if (ks_thread_create(&tids[spawned], smp_worker_entry, w)) {
                    workers[spawned++] = w;
                } else {
                    ks_aligned_free(w);
                }
            }
        }
    }

    /* 5. Main thread iterative deepening */
    e->thread_id   = 0;
    e->num_threads = spawned + 1;
    bool in_check = is_square_attacked(e, e->king_sq[e->stm], e->stm ^ 1u);
    int max_d = (e->max_depth > 0 && e->max_depth < MAX_PLY - 4) ? e->max_depth : (MAX_PLY - 4);
    int16_t prev_score = 0;
    int stable_best_cnt = 0;
    int64_t prev_elapsed = 0;
    int completed_depth = 0;

    for (int depth = 1; depth <= max_d; depth++) {
        e->cur_depth = depth;
        e->seldepth  = 0;
        int16_t alpha = -SCORE_INF, beta = SCORE_INF;
        int16_t delta = 25;
        if (depth >= 4 && prev_score > -SCORE_MATE_IN_MAX && prev_score < SCORE_MATE_IN_MAX) {
            alpha = (int16_t)(prev_score - delta);
            beta  = (int16_t)(prev_score + delta);
        }

        int16_t score = 0;
        for (;;) {
            score = negamax(e, 0, depth, alpha, beta, in_check, true, false, depth);
            if (e->abort_search) break;
            if (score <= alpha) {
                beta  = (int16_t)((alpha + beta) / 2);
                alpha = (delta >= 400) ? -SCORE_INF : (int16_t)(score - delta);
                delta = (int16_t)(delta * 2);
            } else if (score >= beta) {
                beta  = (delta >= 400) ? SCORE_INF : (int16_t)(score + delta);
                delta = (int16_t)(delta * 2);
            } else {
                break;
            }
        }

        if (e->abort_search) break;

        if (e->pv_len[0] > 0 && e->pv_table[0][0] != MOVE_NONE) {
            Move new_best = e->pv_table[0][0];
            if (new_best == best_move) stable_best_cnt++;
            else                       stable_best_cnt = 0;
            best_move = new_best;
            e->root_pv_len = e->pv_len[0];
            for (int i = 0; i < e->root_pv_len; i++) e->root_pv[i] = e->pv_table[0][i];
        }
        e->best_score = score;
        completed_depth = depth;

        uint64_t total_nodes  = e->nodes   + atomic_load_explicit(&helper_nodes,   memory_order_relaxed);
        uint64_t total_tbhits = e->tb_hits + atomic_load_explicit(&helper_tb_hits, memory_order_relaxed);
        if (!e->silent) {
            uci_report_pv(e, depth, score, total_nodes, total_tbhits, e->tt ? tt_hashfull(e->tt) : 0);
        }

        if (e->node_limit > 0 && total_nodes >= e->node_limit) break;

        if (e->pondering && e->ponderhit_flag &&
            atomic_load_explicit(e->ponderhit_flag, memory_order_acquire)) {
            e->pondering = false;
            e->time_start_ms = now_ms();
        }

        if (e->time_limited && !e->pondering) {
            if (e->root_move_count == 1 && depth >= 4) break;
            if (score >= SCORE_MATE_IN_MAX) break;

            int64_t elapsed = now_ms() - e->time_start_ms;
            int64_t iter_ms = elapsed - prev_elapsed;
            if (iter_ms < 0) iter_ms = 0;
            prev_elapsed = elapsed;
            int64_t soft = e->soft_limit_ms;

            if (e->fixed_movetime) {
                if (elapsed >= (soft * 75) / 100) break;
            } else {
                bool decided = (score >= 1500 || score <= -1500);
                bool tb_decided = (score >= TB_SCORE_WIN - 100 || score <= TB_SCORE_LOSS + 100);

                if (depth >= 6 && e->nodes > 0) {
                    uint64_t bm_nodes = 0;
                    for (int r = 0; r < e->root_move_count; r++) {
                        if (e->root_moves[r] == best_move) {
                            bm_nodes = e->root_move_nodes[r];
                            break;
                        }
                    }
                    double frac = (double)bm_nodes / (double)e->nodes;
                    double scale = 1.0;
                    if (frac > 0.80 && stable_best_cnt >= 3) scale = 0.65;
                    else if (frac < 0.45 && !decided)        scale = 1.35;
                    if (!decided && score + 30 < prev_score) scale *= 1.35;
                    else if (stable_best_cnt >= 5)           scale *= 0.85;
                    if (tb_decided && depth >= 12 && stable_best_cnt >= 3) {
                        scale *= 0.30;
                    } else if (decided && stable_best_cnt >= 3) {
                        scale *= 0.45;
                    }
                    soft = (int64_t)((double)soft * scale);
                    if (soft > e->hard_limit_ms) soft = e->hard_limit_ms;
                }
                if (elapsed >= soft) break;
                /* Avoid starting a new iteration likely to abort halfway past hard_limit_ms */
                if (depth >= 8 && stable_best_cnt >= 2 && (decided || score + 25 >= prev_score) &&
                    elapsed + iter_ms > (soft * 13) / 10) {
                    break;
                }
            }
        }
        prev_score = score;
    }

    atomic_store_explicit(&smp_stop, true, memory_order_release);
    for (int i = 0; i < spawned; i++) {
        ks_thread_join(tids[i]);
        ks_aligned_free(workers[i]);
    }
    free(workers);
    free(tids);

    e->nodes         += atomic_load_explicit(&helper_nodes,   memory_order_relaxed);
    e->tb_hits       += atomic_load_explicit(&helper_tb_hits, memory_order_relaxed);
    e->smp_stop       = nullptr;
    e->shared_nodes   = nullptr;
    e->shared_tb_hits = nullptr;

    if (limit_active && elo_sigma > 0 && e->root_move_count > 1 && completed_depth >= 1) {
        int16_t picked_score = e->best_score;
        Move picked = elo_pick_root_move(e, best_move, e->best_score, completed_depth,
                                         e->opt_uci_elo, elo_sigma, elo_max_drop, elo_cand_d,
                                         &picked_score);
        if (picked != MOVE_NONE && picked != best_move) {
            best_move      = picked;
            e->best_score  = picked_score;
            e->root_pv[0]  = picked;
            e->root_pv_len = 1;
            if (!e->silent) {
                uci_report_pv(e, completed_depth, picked_score, e->nodes, e->tb_hits,
                              e->tt ? tt_hashfull(e->tt) : 0);
            }
        }
    }

    e->node_limit = orig_node_limit;
    e->max_depth  = orig_max_depth;
    return best_move;
}

/* ---- Exact Forced-Mate Solver (go mate N) ---- */
static bool mate_dfs(Engine *e, int ply, int plies_left, bool attacker_turn, Move *out_move) {
    if (check_abort_fast(e)) return false;
    if (ply >= MAX_PLY - 2) return false;

    Move moves[MAX_MOVES];
    int n = gen_legal_moves(e, moves);
    bool in_check = is_square_attacked(e, e->king_sq[e->stm], e->stm ^ 1u);

    if (n == 0) return (!attacker_turn && in_check);
    if (plies_left == 0) return false;

    if (attacker_turn) {
        /* Try checking moves first for fast cutoffs */
        int chk_cnt = 0;
        for (int i = 0; i < n; i++) {
            if (gives_check(e, moves[i])) {
                Move tmp = moves[chk_cnt]; moves[chk_cnt] = moves[i]; moves[i] = tmp;
                chk_cnt++;
            }
        }
        for (int i = 0; i < n; i++) {
            do_move(e, ply, moves[i]);
            bool ok = mate_dfs(e, ply + 1, plies_left - 1, false, nullptr);
            undo_move(e, ply, moves[i]);
            if (e->abort_search) return false;
            if (ok) {
                if (out_move) *out_move = moves[i];
                return true;
            }
        }
        return false;
    } else {
        for (int i = 0; i < n; i++) {
            do_move(e, ply, moves[i]);
            bool ok = mate_dfs(e, ply + 1, plies_left - 1, true, nullptr);
            undo_move(e, ply, moves[i]);
            if (e->abort_search) return false;
            if (!ok) return false;
        }
        return true;
    }
}

Move search_mate(Engine *e, int max_mate_moves) {
    bitboard_init();
    e->nodes         = 0;
    e->tb_hits       = 0;
    e->seldepth      = 0;
    e->abort_search  = false;
    e->time_cnt      = 2048;
    e->start_time_ms = now_ms();

    if (max_mate_moves < 1) max_mate_moves = 1;
    if (max_mate_moves > 10) max_mate_moves = 10;

    Move found = MOVE_NONE;
    for (int m = 1; m <= max_mate_moves; m++) {
        int plies = 2 * m - 1;
        if (mate_dfs(e, 0, plies, true, &found)) {
            int16_t sc = (int16_t)(SCORE_MATE - plies);
            e->seldepth    = plies;
            e->best_score  = sc;
            e->root_pv[0]  = found;
            e->root_pv_len = 1;
            if (!e->silent) uci_report_pv(e, plies, sc, e->nodes, 0, 0);
            return found;
        }
        if (e->abort_search) break;
    }

    e->root_move_count = gen_legal_moves(e, e->root_moves);
    return (e->root_move_count > 0) ? e->root_moves[0] : MOVE_NONE;
}
