#define _POSIX_C_SOURCE 200809L
#include "syzygy.h"
#include "knightstalker.h"
#include "fathom/tbprobe.h"
#include <string.h>

static bool g_tb_initialized = false;

bool syzygy_init(const char *path) {
    if (!path || path[0] == '\0' || strcmp(path, "<empty>") == 0) {
        if (g_tb_initialized) {
            tb_free();
            g_tb_initialized = false;
        }
        return true;
    }
    if (g_tb_initialized) {
        tb_free();
        g_tb_initialized = false;
    }
    bool ok = tb_init(path);
    g_tb_initialized = true;
    return ok;
}

void syzygy_free(void) {
    if (g_tb_initialized) {
        tb_free();
        g_tb_initialized = false;
    }
}

unsigned syzygy_largest(void) {
    return TB_LARGEST;
}

/* Zero-conversion direct Bitboard WDL probe! */
bool syzygy_probe_wdl(const Engine *e, int ply, int16_t *out_score, uint8_t *out_bound) {
    if (TB_LARGEST == 0 || e->halfmove_clock != 0 || e->castling != 0) return false;

    int limit = e->opt_syzygy_probe_limit;
    if (limit > (int)TB_LARGEST) limit = (int)TB_LARGEST;
    if (limit < 3 || bb_popcount(e->occ_all) > limit) return false;

    unsigned ep = (e->ep_sq < 64u) ? (unsigned)e->ep_sq : 0u;
    unsigned res = tb_probe_wdl(
        e->occ[WHITE], e->occ[BLACK],
        e->bb[WHITE][PT_KING]   | e->bb[BLACK][PT_KING],
        e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN],
        e->bb[WHITE][PT_ROOK]   | e->bb[BLACK][PT_ROOK],
        e->bb[WHITE][PT_BISHOP] | e->bb[BLACK][PT_BISHOP],
        e->bb[WHITE][PT_KNIGHT] | e->bb[BLACK][PT_KNIGHT],
        e->bb[WHITE][PT_PAWN]   | e->bb[BLACK][PT_PAWN],
        0, 0, ep, (e->stm == WHITE));

    if (res == TB_RESULT_FAILED) return false;

    bool rule50 = e->opt_syzygy_50_move_rule;
    switch (res) {
    case TB_WIN:
        *out_score = (int16_t)(TB_SCORE_WIN - ply);
        *out_bound = TT_LOWER;
        return true;
    case TB_CURSED_WIN:
        *out_score = rule50 ? 0 : (int16_t)(TB_SCORE_WIN - ply);
        *out_bound = rule50 ? TT_EXACT : TT_LOWER;
        return true;
    case TB_DRAW:
        *out_score = 0;
        *out_bound = TT_EXACT;
        return true;
    case TB_BLESSED_LOSS:
        *out_score = rule50 ? 0 : (int16_t)(TB_SCORE_LOSS + ply);
        *out_bound = rule50 ? TT_EXACT : TT_UPPER;
        return true;
    case TB_LOSS:
        *out_score = (int16_t)(TB_SCORE_LOSS + ply);
        *out_bound = TT_UPPER;
        return true;
    default:
        return false;
    }
}

bool syzygy_probe_root(const Engine *e, uint16_t *out_move, int16_t *out_score, int *out_dtz) {
    if (TB_LARGEST == 0 || e->castling != 0) return false;

    int limit = e->opt_syzygy_probe_limit;
    if (limit > (int)TB_LARGEST) limit = (int)TB_LARGEST;
    if (limit < 3 || bb_popcount(e->occ_all) > limit) return false;

    unsigned ep = (e->ep_sq < 64u) ? (unsigned)e->ep_sq : 0u;
    unsigned rule50 = e->opt_syzygy_50_move_rule ? (unsigned)e->halfmove_clock : 0u;

    unsigned res = tb_probe_root(
        e->occ[WHITE], e->occ[BLACK],
        e->bb[WHITE][PT_KING]   | e->bb[BLACK][PT_KING],
        e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN],
        e->bb[WHITE][PT_ROOK]   | e->bb[BLACK][PT_ROOK],
        e->bb[WHITE][PT_BISHOP] | e->bb[BLACK][PT_BISHOP],
        e->bb[WHITE][PT_KNIGHT] | e->bb[BLACK][PT_KNIGHT],
        e->bb[WHITE][PT_PAWN]   | e->bb[BLACK][PT_PAWN],
        rule50, 0, ep, (e->stm == WHITE), nullptr);

    if (res == TB_RESULT_FAILED || res == TB_RESULT_CHECKMATE || res == TB_RESULT_STALEMATE) {
        return false;
    }

    int from       = (int)TB_GET_FROM(res);
    int to         = (int)TB_GET_TO(res);
    unsigned promo = TB_GET_PROMOTES(res);
    unsigned is_ep = TB_GET_EP(res);
    unsigned wdl   = TB_GET_WDL(res);
    unsigned dtz   = TB_GET_DTZ(res);

    bool is_cap = (e->board[to] != NO_PIECE);
    uint8_t flags = is_cap ? MF_CAP : MF_QUIET;
    if (is_ep) {
        flags = MF_EP;
    } else if (promo != TB_PROMOTES_NONE) {
        switch (promo) {
        case TB_PROMOTES_QUEEN:  flags = is_cap ? MF_PROMO_CAP_Q : MF_PROMO_Q; break;
        case TB_PROMOTES_ROOK:   flags = is_cap ? MF_PROMO_CAP_R : MF_PROMO_R; break;
        case TB_PROMOTES_BISHOP: flags = is_cap ? MF_PROMO_CAP_B : MF_PROMO_B; break;
        case TB_PROMOTES_KNIGHT: flags = is_cap ? MF_PROMO_CAP_N : MF_PROMO_N; break;
        default: break;
        }
    } else if (pc_type(e->board[from]) == PT_PAWN && (to - from == 16 || from - to == 16)) {
        flags = MF_DOUBLE_PUSH;
    }

    int16_t sc = 0;
    if (wdl == TB_WIN) sc = (int16_t)(TB_SCORE_WIN - (int)dtz);
    else if (wdl == TB_LOSS) sc = (int16_t)(TB_SCORE_LOSS + (int)dtz);
    else if (wdl == TB_CURSED_WIN) sc = e->opt_syzygy_50_move_rule ? 0 : (int16_t)(TB_SCORE_WIN - (int)dtz);
    else if (wdl == TB_BLESSED_LOSS) sc = e->opt_syzygy_50_move_rule ? 0 : (int16_t)(TB_SCORE_LOSS + (int)dtz);

    *out_move  = make_move(from, to, flags);
    *out_score = sc;
    if (out_dtz) *out_dtz = (int)dtz;
    return true;
}
