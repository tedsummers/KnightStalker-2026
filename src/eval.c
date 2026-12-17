#include "knightstalker.h"
#include "eval_params.h"

/* ============================================================================
 * Pure 64-Square Bitboard Tapered Evaluation (PeSTO MG/EG + Bitboard Structure
 * + Threats + Safe King-Ring Checks + Optional Texel Trace Hook)
 * ============================================================================ */

#ifdef KS_TEXEL_TRACE
/* Parameter layout for Texel linear-trace tuning (mirrors eval_params.h 1:1) */
enum {
    TP_MAT       = 0,                         /* 5   (0..4)     */
    TP_PST       = TP_MAT + 5,                /* 384 (5..388)   */
    TP_MOB_N     = TP_PST + 384,              /* 9   (389..397) */
    TP_MOB_B     = TP_MOB_N + 9,              /* 14  (398..411) */
    TP_MOB_R     = TP_MOB_B + 14,             /* 15  (412..426) */
    TP_MOB_Q     = TP_MOB_R + 15,             /* 28  (427..454) */
    TP_PASSED    = TP_MOB_Q + 28,             /* 8   (455..462) */
    TP_CONNECTED = TP_PASSED + 8,             /* 8   (463..470) */
    TP_PHALANX   = TP_CONNECTED + 8,          /* 8   (471..478) */
    TP_CANDIDATE = TP_PHALANX + 8,            /* 8   (479..486) */
    TP_STORM     = TP_CANDIDATE + 8,          /* 5   (487..491) */
    TP_SCALAR    = TP_STORM + 5,              /* ES_COUNT       */
    TP_TOTAL     = TP_SCALAR + ES_COUNT
};

typedef struct {
    int16_t coeff_mg[TP_TOTAL];
    int16_t coeff_eg[TP_TOTAL];
    int     fixed_mg;
    int     fixed_eg;
    int     phase;
    float   eg_scale;
    uint8_t stm;
    bool    has_override;
    int16_t override_score;
} EvalTraceFull;

static EvalTraceFull *g_trace = nullptr;
#define TR_MG(idx, c) do { if (g_trace) g_trace->coeff_mg[(idx)] += (int16_t)(c); } while (0)
#define TR_EG(idx, c) do { if (g_trace) g_trace->coeff_eg[(idx)] += (int16_t)(c); } while (0)
#define TR_BOTH(idx, c) do { if (g_trace) { g_trace->coeff_mg[(idx)] += (int16_t)(c); g_trace->coeff_eg[(idx)] += (int16_t)(c); } } while (0)
#define TR_FIX_MG(v) do { if (g_trace) g_trace->fixed_mg += (v); } while (0)
#define TR_FIX_EG(v) do { if (g_trace) g_trace->fixed_eg += (v); } while (0)
#else
#define TR_MG(idx, c)   ((void)0)
#define TR_EG(idx, c)   ((void)0)
#define TR_BOTH(idx, c) ((void)0)
#define TR_FIX_MG(v)    ((void)0)
#define TR_FIX_EG(v)    ((void)0)
#endif

static inline int chebyshev_dist(int s1, int s2) {
    int dr = (s1 >> 3) - (s2 >> 3); if (dr < 0) dr = -dr;
    int df = (s1 & 7)  - (s2 & 7);  if (df < 0) df = -df;
    return (dr > df) ? dr : df;
}

static inline int bb_msb(Bitboard b) {
    return 63 - __builtin_clzll(b);
}

static inline int16_t king_mopup_bonus(int win_k, int lose_k) {
    int lr = lose_k >> 3, lf = lose_k & 7;
    int cd_r = (lr < 4) ? (3 - lr) : (lr - 4);
    int cd_f = (lf < 4) ? (3 - lf) : (lf - 4);
    int center_dist = cd_r + cd_f;
    int dr = (win_k >> 3) - lr; if (dr < 0) dr = -dr;
    int df = (win_k & 7)  - lf; if (df < 0) df = -df;
    return (int16_t)(center_dist * 14 + (14 - (dr + df)) * 5);
}

/* Cached Bitboard Pawn Structure + Pawn Material/PST Evaluation (4096-entry per-thread pawn hash) */
static void eval_pawns_bb(Engine *e, int *out_mg, int *out_eg, Bitboard passed_bb[2]) {
    uint64_t ph = e->pawn_hash;
    PawnHashEntry *entry = &e->pawn_tt[ph & PAWN_HASH_MASK];
#ifndef KS_TEXEL_TRACE
    if (entry->key == ph && ph != 0) {
        *out_mg += entry->mg;
        *out_eg += entry->eg;
        passed_bb[0] = entry->passed_bb[0];
        passed_bb[1] = entry->passed_bb[1];
        return;
    }
#endif

    int mg = 0, eg = 0;
    Bitboard pbb[2] = { 0, 0 };

    Bitboard wp = e->bb[WHITE][PT_PAWN];
    Bitboard bp = e->bb[BLACK][PT_PAWN];
    Bitboard wp_att = white_pawn_attacks_bb(wp);
    Bitboard bp_att = black_pawn_attacks_bb(bp);

    /* White pawns */
    Bitboard b = wp;
    while (b) {
        int sq = bb_pop_lsb(&b);
        mg += MAT_MG[PT_PAWN] + MG_PST[PT_PAWN][sq];
        eg += MAT_EG[PT_PAWN] + EG_PST[PT_PAWN][sq];
        TR_BOTH(TP_MAT + PT_PAWN, 1);
        TR_BOTH(TP_PST + PT_PAWN * 64 + sq, 1);

        int r = sq >> 3, f = sq & 7;
        Bitboard sbb = sq_bb(sq);
        Bitboard ranks_le = (UINT64_C(1) << ((r + 1) * 8)) - 1;
        Bitboard ranks_gt = ~ranks_le;
        Bitboard file_ahead = FILE_BB[f] & ranks_gt;
        bool half_open = (FILE_BB[f] & bp) == 0;
        bool doubled   = (wp & file_ahead) != 0;
        bool isolated  = (wp & ADJ_FILES_BB[f]) == 0;
        bool defended  = (wp_att & sbb) != 0;
        bool phalanx   = (wp & RANK_BB[r] & ADJ_FILES_BB[f]) != 0;

        if (doubled) {
            mg += SCALAR_MG[ES_DOUBLED]; eg += SCALAR_EG[ES_DOUBLED];
            TR_BOTH(TP_SCALAR + ES_DOUBLED, 1);
        }
        if (isolated) {
            mg += SCALAR_MG[ES_ISO]; eg += SCALAR_EG[ES_ISO];
            TR_BOTH(TP_SCALAR + ES_ISO, 1);
            if (half_open) {
                mg += SCALAR_MG[ES_ISO_OPEN]; eg += SCALAR_EG[ES_ISO_OPEN];
                TR_BOTH(TP_SCALAR + ES_ISO_OPEN, 1);
            }
        } else if (!defended && !phalanx && (wp & ADJ_FILES_BB[f] & ranks_le) == 0) {
            Bitboard stop_bb = sq_bb(sq + 8);
            if (bp_att & stop_bb) {
                mg += SCALAR_MG[ES_BACKWARD]; eg += SCALAR_EG[ES_BACKWARD];
                TR_BOTH(TP_SCALAR + ES_BACKWARD, 1);
                if (half_open) {
                    mg += SCALAR_MG[ES_BACKWARD_OPEN]; eg += SCALAR_EG[ES_BACKWARD_OPEN];
                    TR_BOTH(TP_SCALAR + ES_BACKWARD_OPEN, 1);
                }
            }
        }

        if (defended) {
            mg += CONNECTED_MG[r]; eg += CONNECTED_EG[r];
            TR_BOTH(TP_CONNECTED + r, 1);
        }
        if (phalanx) {
            mg += PHALANX_MG[r]; eg += PHALANX_EG[r];
            TR_BOTH(TP_PHALANX + r, 1);
        }

        if ((PASSED_MASK[WHITE][sq] & bp) == 0 && !doubled) {
            mg += PASSED_MG[r]; eg += PASSED_EG[r];
            TR_BOTH(TP_PASSED + r, 1);
            if (defended) {
                mg += SCALAR_MG[ES_PASSED_DEF]; eg += SCALAR_EG[ES_PASSED_DEF];
                TR_BOTH(TP_SCALAR + ES_PASSED_DEF, 1);
            }
            pbb[WHITE] |= sbb;
        } else if (!doubled && (bp & file_ahead) == 0) {
            int helpers  = bb_popcount(wp & ADJ_FILES_BB[f] & ranks_le);
            int sentries = bb_popcount(bp & ADJ_FILES_BB[f] & ranks_gt);
            if (helpers >= sentries && helpers > 0) {
                mg += CANDIDATE_MG[r]; eg += CANDIDATE_EG[r];
                TR_BOTH(TP_CANDIDATE + r, 1);
            }
        }
    }

    /* Black pawns */
    b = bp;
    while (b) {
        int sq = bb_pop_lsb(&b);
        int psq = sq ^ 56;
        mg -= MAT_MG[PT_PAWN] + MG_PST[PT_PAWN][psq];
        eg -= MAT_EG[PT_PAWN] + EG_PST[PT_PAWN][psq];
        TR_BOTH(TP_MAT + PT_PAWN, -1);
        TR_BOTH(TP_PST + PT_PAWN * 64 + psq, -1);

        int r = sq >> 3, f = sq & 7;
        int rel_r = 7 - r;
        Bitboard sbb = sq_bb(sq);
        Bitboard ranks_lt = (UINT64_C(1) << (r * 8)) - 1;
        Bitboard ranks_ge = ~ranks_lt;
        Bitboard file_ahead = FILE_BB[f] & ranks_lt;
        bool half_open = (FILE_BB[f] & wp) == 0;
        bool doubled   = (bp & file_ahead) != 0;
        bool isolated  = (bp & ADJ_FILES_BB[f]) == 0;
        bool defended  = (bp_att & sbb) != 0;
        bool phalanx   = (bp & RANK_BB[r] & ADJ_FILES_BB[f]) != 0;

        if (doubled) {
            mg -= SCALAR_MG[ES_DOUBLED]; eg -= SCALAR_EG[ES_DOUBLED];
            TR_BOTH(TP_SCALAR + ES_DOUBLED, -1);
        }
        if (isolated) {
            mg -= SCALAR_MG[ES_ISO]; eg -= SCALAR_EG[ES_ISO];
            TR_BOTH(TP_SCALAR + ES_ISO, -1);
            if (half_open) {
                mg -= SCALAR_MG[ES_ISO_OPEN]; eg -= SCALAR_EG[ES_ISO_OPEN];
                TR_BOTH(TP_SCALAR + ES_ISO_OPEN, -1);
            }
        } else if (!defended && !phalanx && (bp & ADJ_FILES_BB[f] & ranks_ge) == 0) {
            Bitboard stop_bb = sq_bb(sq - 8);
            if (wp_att & stop_bb) {
                mg -= SCALAR_MG[ES_BACKWARD]; eg -= SCALAR_EG[ES_BACKWARD];
                TR_BOTH(TP_SCALAR + ES_BACKWARD, -1);
                if (half_open) {
                    mg -= SCALAR_MG[ES_BACKWARD_OPEN]; eg -= SCALAR_EG[ES_BACKWARD_OPEN];
                    TR_BOTH(TP_SCALAR + ES_BACKWARD_OPEN, -1);
                }
            }
        }

        if (defended) {
            mg -= CONNECTED_MG[rel_r]; eg -= CONNECTED_EG[rel_r];
            TR_BOTH(TP_CONNECTED + rel_r, -1);
        }
        if (phalanx) {
            mg -= PHALANX_MG[rel_r]; eg -= PHALANX_EG[rel_r];
            TR_BOTH(TP_PHALANX + rel_r, -1);
        }
        if ((PASSED_MASK[BLACK][sq] & wp) == 0 && !doubled) {
            mg -= PASSED_MG[rel_r]; eg -= PASSED_EG[rel_r];
            TR_BOTH(TP_PASSED + rel_r, -1);
            if (defended) {
                mg -= SCALAR_MG[ES_PASSED_DEF]; eg -= SCALAR_EG[ES_PASSED_DEF];
                TR_BOTH(TP_SCALAR + ES_PASSED_DEF, -1);
            }
            pbb[BLACK] |= sbb;
        } else if (!doubled && (wp & file_ahead) == 0) {
            int helpers  = bb_popcount(bp & ADJ_FILES_BB[f] & ranks_ge);
            int sentries = bb_popcount(wp & ADJ_FILES_BB[f] & ranks_lt);
            if (helpers >= sentries && helpers > 0) {
                mg -= CANDIDATE_MG[rel_r]; eg -= CANDIDATE_EG[rel_r];
                TR_BOTH(TP_CANDIDATE + rel_r, -1);
            }
        }
    }

    /* Connected passed pawns bonus */
    Bitboard wconn = pbb[WHITE] & (shift_east(pbb[WHITE]) | shift_west(pbb[WHITE]));
    while (wconn) {
        int r = bb_pop_lsb(&wconn) >> 3;
        mg += r * SCALAR_MG[ES_CONN_PASSER];
        eg += r * SCALAR_EG[ES_CONN_PASSER];
        TR_BOTH(TP_SCALAR + ES_CONN_PASSER, r);
    }
    Bitboard bconn = pbb[BLACK] & (shift_east(pbb[BLACK]) | shift_west(pbb[BLACK]));
    while (bconn) {
        int rel_r = 7 - (bb_pop_lsb(&bconn) >> 3);
        mg -= rel_r * SCALAR_MG[ES_CONN_PASSER];
        eg -= rel_r * SCALAR_EG[ES_CONN_PASSER];
        TR_BOTH(TP_SCALAR + ES_CONN_PASSER, -rel_r);
    }

    entry->key = ph;
    entry->passed_bb[0] = pbb[0];
    entry->passed_bb[1] = pbb[1];
    entry->mg  = (int16_t)mg;
    entry->eg  = (int16_t)eg;

    *out_mg += mg;
    *out_eg += eg;
    passed_bb[0] = pbb[0];
    passed_bb[1] = pbb[1];
}

int16_t eval_position(Engine *e) {
    /* 1. Fast specialized endgame recognizers (exact 24 KB KPK bitbase, KBNK, KBPK, KQKP) */
    if (KS_UNLIKELY(e->phase <= 4)) {
        int16_t eg_override = 0;
        if (endgame_eval(e, &eg_override)) {
#ifdef KS_TEXEL_TRACE
            if (g_trace) {
                g_trace->has_override   = true;
                g_trace->override_score = eg_override;
            }
#endif
            return eg_override;
        }
    }

    int mg = 0, eg = 0;
    bool spec = e->opt_speculative_mode;
    int mob_mg_acc = 0;

    Bitboard occ = e->occ_all;
    Bitboard wp  = e->bb[WHITE][PT_PAWN];
    Bitboard bp  = e->bb[BLACK][PT_PAWN];
    Bitboard wp_att = white_pawn_attacks_bb(wp);
    Bitboard bp_att = black_pawn_attacks_bb(bp);

    int wk = e->king_sq[WHITE];
    int bk = e->king_sq[BLACK];
    Bitboard king_zone[2] = { KING_ATT[wk] | sq_bb(wk), KING_ATT[bk] | sq_bb(bk) };
    int king_att_cnt[2] = { 0, 0 };
    int king_att_wgt[2] = { 0, 0 };

    Bitboard att_by[2][6] = { { 0 } };
    att_by[WHITE][PT_PAWN] = wp_att;
    att_by[BLACK][PT_PAWN] = bp_att;
    att_by[WHITE][PT_KING] = KING_ATT[wk];
    att_by[BLACK][PT_KING] = KING_ATT[bk];

    /* 2. Cached Bitboard Pawn Structure + Pawn Material & PSTs */
    Bitboard passed_bb[2] = { 0, 0 };
    eval_pawns_bb(e, &mg, &eg, passed_bb);
    if (KS_UNLIKELY(spec)) {
        mg -= 18 * (bb_popcount(wp) - bb_popcount(bp));
    }

    /* King PSTs */
    mg += MG_PST[PT_KING][wk] - MG_PST[PT_KING][bk ^ 56];
    eg += EG_PST[PT_KING][wk] - EG_PST[PT_KING][bk ^ 56];
    TR_BOTH(TP_PST + PT_KING * 64 + wk, 1);
    TR_BOTH(TP_PST + PT_KING * 64 + (bk ^ 56), -1);

    /* 3. Piece Material, PSTs, Safe Bitboard Mobility, Outposts, Rook Files & King Attacks */
    static const Bitboard KING_FLANK[8] = {
        UINT64_C(0x0707070707070707), /* a: a-c */
        UINT64_C(0x0707070707070707), /* b: a-c */
        UINT64_C(0x0F0F0F0F0F0F0F0F), /* c: a-d */
        UINT64_C(0x3C3C3C3C3C3C3C3C), /* d: c-f */
        UINT64_C(0x3C3C3C3C3C3C3C3C), /* e: c-f */
        UINT64_C(0xF0F0F0F0F0F0F0F0), /* f: e-h */
        UINT64_C(0xE0E0E0E0E0E0E0E0), /* g: f-h */
        UINT64_C(0xE0E0E0E0E0E0E0E0), /* h: f-h */
    };
    Bitboard all_pawns = wp | bp;
    int pawn_adj = bb_popcount(all_pawns) - 8;
    for (uint8_t c = 0; c < 2; c++) {
        uint8_t opp = c ^ 1u;
        int sign = (c == WHITE) ? 1 : -1;
        Bitboard own_p  = (c == WHITE) ? wp : bp;
        Bitboard opp_p  = (c == WHITE) ? bp : wp;
        Bitboard own_pa = (c == WHITE) ? wp_att : bp_att;
        Bitboard opp_pa = (c == WHITE) ? bp_att : wp_att;
        Bitboard safe_mob = ~(e->occ[c] | opp_pa);
        Bitboard opp_kz   = king_zone[opp];
        Bitboard blocked_own_p = own_p & ((c == WHITE) ? (opp_p >> 8) : (opp_p << 8));

        if ((all_pawns & KING_FLANK[e->king_sq[c] & 7]) == 0) {
            mg += sign * SCALAR_MG[ES_KING_PAWNLESS_FLANK];
            eg += sign * SCALAR_EG[ES_KING_PAWNLESS_FLANK];
            TR_BOTH(TP_SCALAR + ES_KING_PAWNLESS_FLANK, sign);
        }

        /* Knights */
        Bitboard b = e->bb[c][PT_KNIGHT];
        if (bb_more_than_one(b)) {
            mg += sign * SCALAR_MG[ES_KNIGHT_PAIR];
            eg += sign * SCALAR_EG[ES_KNIGHT_PAIR];
            TR_BOTH(TP_SCALAR + ES_KNIGHT_PAIR, sign);
        }
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            mg += sign * (MAT_MG[PT_KNIGHT] + MG_PST[PT_KNIGHT][psq]);
            eg += sign * (MAT_EG[PT_KNIGHT] + EG_PST[PT_KNIGHT][psq]);
            TR_BOTH(TP_MAT + PT_KNIGHT, sign);
            TR_BOTH(TP_PST + PT_KNIGHT * 64 + psq, sign);

            Bitboard att = KNIGHT_ATT[sq];
            att_by[c][PT_KNIGHT] |= att;
            int mob = bb_popcount(att & safe_mob);
            mob_mg_acc += sign * MOB_N_MG[mob];
            eg += sign * MOB_N_EG[mob];
            TR_BOTH(TP_MOB_N + mob, sign);
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 2; }

            /* Supported / Unsupported Knight Outpost on ranks 4-6 (rel_r 3..5) */
            int rel_r = (c == WHITE) ? (sq >> 3) : (7 - (sq >> 3));
            if (rel_r >= 3 && rel_r <= 5 && (OUTPOST_MASK[c][sq] & opp_p) == 0) {
                int idx = (own_pa & sq_bb(sq)) ? ES_OUTPOST_SUPP : ES_OUTPOST_UNSUPP;
                mg += sign * SCALAR_MG[idx];
                eg += sign * SCALAR_EG[idx];
                TR_BOTH(TP_SCALAR + idx, sign);
            }
            if (own_pa & sq_bb(sq)) {
                mg += sign * SCALAR_MG[ES_MINOR_PROT_PAWN];
                eg += sign * SCALAR_EG[ES_MINOR_PROT_PAWN];
                TR_BOTH(TP_SCALAR + ES_MINOR_PROT_PAWN, sign);
            }
            if (pawn_adj != 0) {
                mg += sign * pawn_adj * SCALAR_MG[ES_KNIGHT_PAWN_ADJ];
                eg += sign * pawn_adj * SCALAR_EG[ES_KNIGHT_PAWN_ADJ];
                TR_BOTH(TP_SCALAR + ES_KNIGHT_PAWN_ADJ, sign * pawn_adj);
            }
        }

        /* Bishops */
        b = e->bb[c][PT_BISHOP];
        bool has_bpair = bb_more_than_one(b);
        if (has_bpair) {
            mg += sign * SCALAR_MG[ES_BISHOP_PAIR];
            eg += sign * SCALAR_EG[ES_BISHOP_PAIR];
            TR_BOTH(TP_SCALAR + ES_BISHOP_PAIR, sign);
        }
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            mg += sign * (MAT_MG[PT_BISHOP] + MG_PST[PT_BISHOP][psq]);
            eg += sign * (MAT_EG[PT_BISHOP] + EG_PST[PT_BISHOP][psq]);
            TR_BOTH(TP_MAT + PT_BISHOP, sign);
            TR_BOTH(TP_PST + PT_BISHOP * 64 + psq, sign);

            Bitboard att = bishop_attacks(sq, occ);
            att_by[c][PT_BISHOP] |= att;
            int mob = bb_popcount(att & safe_mob);
            if (mob > 13) mob = 13;
            mob_mg_acc += sign * MOB_B_MG[mob];
            eg += sign * MOB_B_EG[mob];
            TR_BOTH(TP_MOB_B + mob, sign);
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 2; }

            Bitboard color_bb = (((sq >> 3) + (sq & 7)) & 1)
                ? UINT64_C(0x55AA55AA55AA55AA)
                : UINT64_C(0xAA55AA55AA55AA55);
            if (!has_bpair) {
                int same_p = bb_popcount(own_p & color_bb);
                mg += sign * same_p * SCALAR_MG[ES_BAD_BISHOP];
                eg += sign * same_p * SCALAR_EG[ES_BAD_BISHOP];
                TR_BOTH(TP_SCALAR + ES_BAD_BISHOP, sign * same_p);
            }
            Bitboard ram_bb = blocked_own_p & color_bb;
            if (ram_bb) {
                int ram_p = bb_popcount(ram_bb);
                mg += sign * ram_p * SCALAR_MG[ES_BISHOP_RAMMED];
                eg += sign * ram_p * SCALAR_EG[ES_BISHOP_RAMMED];
                TR_BOTH(TP_SCALAR + ES_BISHOP_RAMMED, sign * ram_p);
            }
            Bitboard opp_c_bb = opp_p & color_bb;
            if (opp_c_bb) {
                int opp_cp = bb_popcount(opp_c_bb);
                mg += sign * opp_cp * SCALAR_MG[ES_BISHOP_OPP_PAWN];
                eg += sign * opp_cp * SCALAR_EG[ES_BISHOP_OPP_PAWN];
                TR_BOTH(TP_SCALAR + ES_BISHOP_OPP_PAWN, sign * opp_cp);
            }

            /* Supported / Unsupported Bishop Outpost on ranks 4-6 (rel_r 3..5) */
            int rel_r = (c == WHITE) ? (sq >> 3) : (7 - (sq >> 3));
            if (rel_r >= 3 && rel_r <= 5 && (OUTPOST_MASK[c][sq] & opp_p) == 0) {
                int idx = (own_pa & sq_bb(sq)) ? ES_BISHOP_OUTPOST_SUPP : ES_BISHOP_OUTPOST_UNSUPP;
                mg += sign * SCALAR_MG[idx];
                eg += sign * SCALAR_EG[idx];
                TR_BOTH(TP_SCALAR + idx, sign);
            }
            if (own_pa & sq_bb(sq)) {
                mg += sign * SCALAR_MG[ES_MINOR_PROT_PAWN];
                eg += sign * SCALAR_EG[ES_MINOR_PROT_PAWN];
                TR_BOTH(TP_SCALAR + ES_MINOR_PROT_PAWN, sign);
            }
        }

        /* Rooks */
        b = e->bb[c][PT_ROOK];
        if (bb_more_than_one(b)) {
            mg += sign * SCALAR_MG[ES_ROOK_PAIR];
            eg += sign * SCALAR_EG[ES_ROOK_PAIR];
            TR_BOTH(TP_SCALAR + ES_ROOK_PAIR, sign);
        }
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            int f   = sq & 7;
            int rel_r = (c == WHITE) ? (sq >> 3) : (7 - (sq >> 3));
            mg += sign * (MAT_MG[PT_ROOK] + MG_PST[PT_ROOK][psq]);
            eg += sign * (MAT_EG[PT_ROOK] + EG_PST[PT_ROOK][psq]);
            TR_BOTH(TP_MAT + PT_ROOK, sign);
            TR_BOTH(TP_PST + PT_ROOK * 64 + psq, sign);

            Bitboard att = rook_attacks(sq, occ);
            att_by[c][PT_ROOK] |= att;
            int mob = bb_popcount(att & safe_mob);
            if (mob > 14) mob = 14;
            mob_mg_acc += sign * MOB_R_MG[mob];
            eg += sign * MOB_R_EG[mob];
            TR_BOTH(TP_MOB_R + mob, sign);
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 3; }

            if (att & e->bb[c][PT_ROOK]) {
                mg += sign * SCALAR_MG[ES_CONN_ROOK];
                eg += sign * SCALAR_EG[ES_CONN_ROOK];
                TR_BOTH(TP_SCALAR + ES_CONN_ROOK, sign);
            }
            if (att & e->bb[c][PT_QUEEN]) {
                mg += sign * SCALAR_MG[ES_ROOK_QUEEN_BATTERY];
                eg += sign * SCALAR_EG[ES_ROOK_QUEEN_BATTERY];
                TR_BOTH(TP_SCALAR + ES_ROOK_QUEEN_BATTERY, sign);
            }
            if (pawn_adj != 0) {
                mg += sign * pawn_adj * SCALAR_MG[ES_ROOK_PAWN_ADJ];
                eg += sign * pawn_adj * SCALAR_EG[ES_ROOK_PAWN_ADJ];
                TR_BOTH(TP_SCALAR + ES_ROOK_PAWN_ADJ, sign * pawn_adj);
            }

            if ((FILE_BB[f] & own_p) == 0) {
                int idx = ((FILE_BB[f] & opp_p) == 0) ? ES_ROOK_OPEN : ES_ROOK_SEMI;
                mg += sign * SCALAR_MG[idx];
                eg += sign * SCALAR_EG[idx];
                TR_BOTH(TP_SCALAR + idx, sign);
            }
            if (rel_r == 6) {
                int opp_kr = (c == WHITE) ? (bk >> 3) : (7 - (wk >> 3));
                if (opp_kr == 7 || (opp_p & RANK_BB[(c == WHITE) ? 6 : 1])) {
                    mg += sign * SCALAR_MG[ES_ROOK_7TH];
                    eg += sign * SCALAR_EG[ES_ROOK_7TH];
                    TR_BOTH(TP_SCALAR + ES_ROOK_7TH, sign);
                }
            }
        }

        /* Queens */
        b = e->bb[c][PT_QUEEN];
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            mg += sign * (MAT_MG[PT_QUEEN] + MG_PST[PT_QUEEN][psq]);
            eg += sign * (MAT_EG[PT_QUEEN] + EG_PST[PT_QUEEN][psq]);
            TR_BOTH(TP_MAT + PT_QUEEN, sign);
            TR_BOTH(TP_PST + PT_QUEEN * 64 + psq, sign);

            Bitboard att = queen_attacks(sq, occ);
            att_by[c][PT_QUEEN] |= att;
            int mob = bb_popcount(att & safe_mob);
            if (mob > 27) mob = 27;
            mob_mg_acc += sign * MOB_Q_MG[mob];
            eg += sign * MOB_Q_EG[mob];
            TR_BOTH(TP_MOB_Q + mob, sign);
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 5; }
        }
    }

    mg += KS_UNLIKELY(spec) ? ((mob_mg_acc * 135) / 100) : mob_mg_acc;

    Bitboard att_all[2] = {
        att_by[WHITE][PT_PAWN] | att_by[WHITE][PT_KNIGHT] | att_by[WHITE][PT_BISHOP] |
        att_by[WHITE][PT_ROOK] | att_by[WHITE][PT_QUEEN]  | att_by[WHITE][PT_KING],
        att_by[BLACK][PT_PAWN] | att_by[BLACK][PT_KNIGHT] | att_by[BLACK][PT_BISHOP] |
        att_by[BLACK][PT_ROOK] | att_by[BLACK][PT_QUEEN]  | att_by[BLACK][PT_KING]
    };

    /* 3b. Dynamic Passed-Pawn Evaluation (only runs when passed pawns exist!) */
    if (passed_bb[WHITE] | passed_bb[BLACK]) {
        for (uint8_t c = 0; c < 2; c++) {
            Bitboard pb = passed_bb[c];
            if (!pb) continue;
            uint8_t opp = c ^ 1u;
            int sign = (c == WHITE) ? 1 : -1;
            int own_k = e->king_sq[c];
            int opp_k = e->king_sq[opp];
            Bitboard opp_pa = (c == WHITE) ? bp_att : wp_att;
            while (pb) {
                int sq    = bb_pop_lsb(&pb);
                int r     = sq >> 3;
                int f     = sq & 7;
                int rel_r = (c == WHITE) ? r : (7 - r);
                int stop_sq = (c == WHITE) ? (sq + 8) : (sq - 8);
                Bitboard stop_bb = sq_bb(stop_sq);
                Bitboard front_span = (c == WHITE)
                    ? (FILE_BB[f] & ~((UINT64_C(1) << ((r + 1) * 8)) - 1))
                    : (FILE_BB[f] & ((UINT64_C(1) << (r * 8)) - 1));
                Bitboard rear_span = (c == WHITE)
                    ? (FILE_BB[f] & ((UINT64_C(1) << (r * 8)) - 1))
                    : (FILE_BB[f] & ~((UINT64_C(1) << ((r + 1) * 8)) - 1));

                if (e->bb[c][PT_ROOK] & rear_span) {
                    mg += sign * SCALAR_MG[ES_ROOK_BEHIND_PASS];
                    eg += sign * SCALAR_EG[ES_ROOK_BEHIND_PASS];
                    TR_BOTH(TP_SCALAR + ES_ROOK_BEHIND_PASS, sign);
                } else if (e->bb[c][PT_ROOK] & front_span) {
                    mg += sign * SCALAR_MG[ES_ROOK_FRONT_PASS];
                    eg += sign * SCALAR_EG[ES_ROOK_FRONT_PASS];
                    TR_BOTH(TP_SCALAR + ES_ROOK_FRONT_PASS, sign);
                }
                if (e->bb[opp][PT_ROOK] & rear_span) {
                    mg += sign * SCALAR_MG[ES_OPP_ROOK_BEHIND];
                    eg += sign * SCALAR_EG[ES_OPP_ROOK_BEHIND];
                    TR_BOTH(TP_SCALAR + ES_OPP_ROOK_BEHIND, sign);
                }

                if (rel_r >= 3) {
                    int rw = rel_r - 2;
                    bool blockaded = (e->occ[opp] & stop_bb) != 0;

                    int own_d = chebyshev_dist(own_k, stop_sq);
                    int opp_d = chebyshev_dist(opp_k, stop_sq);
                    int scale_d = blockaded ? 1 : 2;
                    int opp_w = (opp_d * rw * scale_d) / 2;
                    int own_w = (own_d * rw * scale_d) / 2;
                    eg += sign * (opp_w * SCALAR_EG[ES_PASS_KPROX_OPP] + own_w * SCALAR_EG[ES_PASS_KPROX_OWN]);
                    TR_EG(TP_SCALAR + ES_PASS_KPROX_OPP, sign * opp_w);
                    TR_EG(TP_SCALAR + ES_PASS_KPROX_OWN, sign * own_w);

                    if (blockaded) {
                        mg += sign * rw * SCALAR_MG[ES_PASS_BLOCKADED];
                        eg += sign * rw * SCALAR_EG[ES_PASS_BLOCKADED];
                        TR_BOTH(TP_SCALAR + ES_PASS_BLOCKADED, sign * rw);
                    } else if ((occ & stop_bb) == 0 && (opp_pa & stop_bb) == 0) {
                        mg += sign * rw * SCALAR_MG[ES_PASS_FREE];
                        eg += sign * rw * SCALAR_EG[ES_PASS_FREE];
                        TR_BOTH(TP_SCALAR + ES_PASS_FREE, sign * rw);
                        if ((front_span & e->occ[opp]) == 0) {
                            eg += sign * rw * SCALAR_EG[ES_PASS_CLEAR];
                            TR_EG(TP_SCALAR + ES_PASS_CLEAR, sign * rw);
                        }
                        if ((front_span & att_all[opp]) == 0) {
                            mg += sign * rw * SCALAR_MG[ES_PASS_SAFE_PATH];
                            eg += sign * rw * SCALAR_EG[ES_PASS_SAFE_PATH];
                            TR_BOTH(TP_SCALAR + ES_PASS_SAFE_PATH, sign * rw);
                        }
                    }

                    if (att_all[c] & stop_bb) {
                        mg += sign * rw * SCALAR_MG[ES_PASS_STOP_DEF];
                        eg += sign * rw * SCALAR_EG[ES_PASS_STOP_DEF];
                        TR_BOTH(TP_SCALAR + ES_PASS_STOP_DEF, sign * rw);
                    }
                    if (att_all[opp] & stop_bb) {
                        mg += sign * rw * SCALAR_MG[ES_PASS_STOP_ATT];
                        eg += sign * rw * SCALAR_EG[ES_PASS_STOP_ATT];
                        TR_BOTH(TP_SCALAR + ES_PASS_STOP_ATT, sign * rw);
                    }
                }

                /* Rule of the Square (unstoppable pawn in pawn endgames) */
                if (e->non_pawn_mat[opp] == 0 && (front_span & occ) == 0) {
                    int promo_sq = (c == WHITE) ? (56 + f) : f;
                    int steps = (7 - rel_r) - (rel_r == 1 ? 1 : 0);
                    int opp_kd = chebyshev_dist(opp_k, promo_sq) - (e->stm == opp ? 1 : 0);
                    if (steps < opp_kd) {
                        int bonus = sign * (280 + rel_r * 25);
                        eg += bonus;
                        TR_FIX_EG(bonus);
                    }
                }
            }
        }
    }

    /* 3c. Threats & Safe King-Ring Checks */
    for (uint8_t c = 0; c < 2; c++) {
        uint8_t opp = c ^ 1u;
        int sign = (c == WHITE) ? 1 : -1;
        Bitboard own_p  = (c == WHITE) ? wp : bp;
        Bitboard opp_p  = (c == WHITE) ? bp : wp;
        Bitboard opp_pa = att_by[opp][PT_PAWN];
        Bitboard opp_minors = e->bb[opp][PT_KNIGHT] | e->bb[opp][PT_BISHOP];
        Bitboard opp_rooks  = e->bb[opp][PT_ROOK];
        Bitboard opp_queens = e->bb[opp][PT_QUEEN];
        Bitboard minor_att  = att_by[c][PT_KNIGHT] | att_by[c][PT_BISHOP];

        /* Pawn threats on enemy pieces */
        Bitboard tb;
        int n;
        if ((tb = att_by[c][PT_PAWN] & opp_minors) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_PAWN_MINOR];
            eg += sign * n * SCALAR_EG[ES_THREAT_PAWN_MINOR];
            TR_BOTH(TP_SCALAR + ES_THREAT_PAWN_MINOR, sign * n);
        }
        if ((tb = att_by[c][PT_PAWN] & opp_rooks) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_PAWN_ROOK];
            eg += sign * n * SCALAR_EG[ES_THREAT_PAWN_ROOK];
            TR_BOTH(TP_SCALAR + ES_THREAT_PAWN_ROOK, sign * n);
        }
        if ((tb = att_by[c][PT_PAWN] & opp_queens) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_PAWN_QUEEN];
            eg += sign * n * SCALAR_EG[ES_THREAT_PAWN_QUEEN];
            TR_BOTH(TP_SCALAR + ES_THREAT_PAWN_QUEEN, sign * n);
        }

        /* Minor threats on enemy rooks/queens */
        if ((tb = minor_att & opp_rooks) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_MINOR_ROOK];
            eg += sign * n * SCALAR_EG[ES_THREAT_MINOR_ROOK];
            TR_BOTH(TP_SCALAR + ES_THREAT_MINOR_ROOK, sign * n);
        }
        if ((tb = minor_att & opp_queens) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_MINOR_QUEEN];
            eg += sign * n * SCALAR_EG[ES_THREAT_MINOR_QUEEN];
            TR_BOTH(TP_SCALAR + ES_THREAT_MINOR_QUEEN, sign * n);
        }

        /* Rook threats on enemy queens */
        if ((tb = att_by[c][PT_ROOK] & opp_queens) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_ROOK_QUEEN];
            eg += sign * n * SCALAR_EG[ES_THREAT_ROOK_QUEEN];
            TR_BOTH(TP_SCALAR + ES_THREAT_ROOK_QUEEN, sign * n);
        }

        /* Undefended (hanging) enemy non-pawn pieces attacked by us */
        if ((tb = (e->occ[opp] & ~opp_p & ~sq_bb(e->king_sq[opp])) & att_all[c] & ~att_all[opp]) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_HANGING];
            eg += sign * n * SCALAR_EG[ES_THREAT_HANGING];
            TR_BOTH(TP_SCALAR + ES_THREAT_HANGING, sign * n);
        }

        /* Undefended enemy pawns attacked by us, plus minor/rook threats on weak pawns & minors */
        Bitboard weak_opp_p = opp_p & ~opp_pa;
        if ((tb = opp_p & att_all[c] & ~att_all[opp]) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_HANGING_PAWN];
            eg += sign * n * SCALAR_EG[ES_THREAT_HANGING_PAWN];
            TR_BOTH(TP_SCALAR + ES_THREAT_HANGING_PAWN, sign * n);
        }
        if ((tb = minor_att & weak_opp_p) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_MINOR_PAWN];
            eg += sign * n * SCALAR_EG[ES_THREAT_MINOR_PAWN];
            TR_BOTH(TP_SCALAR + ES_THREAT_MINOR_PAWN, sign * n);
        }
        if ((tb = att_by[c][PT_ROOK] & weak_opp_p) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_ROOK_PAWN];
            eg += sign * n * SCALAR_EG[ES_THREAT_ROOK_PAWN];
            TR_BOTH(TP_SCALAR + ES_THREAT_ROOK_PAWN, sign * n);
        }
        if ((tb = att_by[c][PT_ROOK] & (opp_minors & ~opp_pa)) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_ROOK_MINOR];
            eg += sign * n * SCALAR_EG[ES_THREAT_ROOK_MINOR];
            TR_BOTH(TP_SCALAR + ES_THREAT_ROOK_MINOR, sign * n);
        }

        /* Safe pawn-push threats onto enemy non-pawn pieces */
        Bitboard push = (c == WHITE) ? ((own_p << 8) & ~occ) : ((own_p >> 8) & ~occ);
        push &= ~opp_pa;
        Bitboard push_att = (c == WHITE) ? white_pawn_attacks_bb(push) : black_pawn_attacks_bb(push);
        if ((tb = push_att & (opp_minors | opp_rooks | opp_queens)) != 0) {
            n = bb_popcount(tb);
            mg += sign * n * SCALAR_MG[ES_THREAT_PAWN_PUSH];
            eg += sign * n * SCALAR_EG[ES_THREAT_PAWN_PUSH];
            TR_BOTH(TP_SCALAR + ES_THREAT_PAWN_PUSH, sign * n);
        }

        /* Safe King-Ring Checks */
        int opp_k = e->king_sq[opp];
        Bitboard safe_chk = ~e->occ[c] & ~att_all[opp];
        if (safe_chk) {
            if ((KNIGHT_ATT[opp_k] & att_by[c][PT_KNIGHT] & safe_chk) != 0) {
                mg += sign * SCALAR_MG[ES_SAFE_CHECK_N];
                eg += sign * SCALAR_EG[ES_SAFE_CHECK_N];
                TR_BOTH(TP_SCALAR + ES_SAFE_CHECK_N, sign);
            }
            Bitboard b_cand = (att_by[c][PT_BISHOP] | att_by[c][PT_QUEEN]) & safe_chk;
            Bitboard r_cand = (att_by[c][PT_ROOK]   | att_by[c][PT_QUEEN]) & safe_chk;
            Bitboard b_chk_sq = b_cand ? bishop_attacks(opp_k, occ) : 0;
            Bitboard r_chk_sq = r_cand ? rook_attacks(opp_k, occ)   : 0;
            if ((b_chk_sq & att_by[c][PT_BISHOP] & safe_chk) != 0) {
                mg += sign * SCALAR_MG[ES_SAFE_CHECK_B];
                eg += sign * SCALAR_EG[ES_SAFE_CHECK_B];
                TR_BOTH(TP_SCALAR + ES_SAFE_CHECK_B, sign);
            }
            if ((r_chk_sq & att_by[c][PT_ROOK] & safe_chk) != 0) {
                mg += sign * SCALAR_MG[ES_SAFE_CHECK_R];
                eg += sign * SCALAR_EG[ES_SAFE_CHECK_R];
                TR_BOTH(TP_SCALAR + ES_SAFE_CHECK_R, sign);
            }
            if (((b_chk_sq | r_chk_sq) & att_by[c][PT_QUEEN] & safe_chk) != 0) {
                mg += sign * SCALAR_MG[ES_SAFE_CHECK_Q];
                eg += sign * SCALAR_EG[ES_SAFE_CHECK_Q];
                TR_BOTH(TP_SCALAR + ES_SAFE_CHECK_Q, sign);
            }
        }
    }

    /* 4. King Safety: Castled Pawn Shield, Enemy Pawn Storm, Open Files & Attack Zone */
    for (uint8_t c = 0; c < 2; c++) {
        uint8_t opp = c ^ 1u;
        if (!e->bb[opp][PT_QUEEN]) continue;
        int sign = (c == WHITE) ? 1 : -1;
        int ksq  = e->king_sq[c];
        int kr   = ksq >> 3;
        int kf   = ksq & 7;
        Bitboard own_p = (c == WHITE) ? wp : bp;
        Bitboard opp_p = (c == WHITE) ? bp : wp;

        int rel_kr = (c == WHITE) ? kr : (7 - kr);
        if (rel_kr <= 1 && (kf <= 2 || kf >= 5)) {
            int center_f = (kf < 1) ? 1 : (kf > 6 ? 6 : kf);
            int ks_mg    = 0;

            for (int f = center_f - 1; f <= center_f + 1; f++) {
                Bitboard own_f = own_p & FILE_BB[f];
                Bitboard opp_f = opp_p & FILE_BB[f];

                if (own_f) {
                    int psq = (c == WHITE) ? bb_lsb(own_f) : bb_msb(own_f);
                    int pr  = (c == WHITE) ? (psq >> 3) : (7 - (psq >> 3));
                    int idx = (pr == 1) ? ES_SHIELD_R1 : ((pr == 2) ? ES_SHIELD_R2 : ES_SHIELD_FAR);
                    ks_mg += SCALAR_MG[idx];
                    TR_MG(TP_SCALAR + idx, sign);
                } else {
                    int idx = (opp_f == 0) ? ES_SHIELD_OPEN : ES_SHIELD_SEMI;
                    ks_mg += SCALAR_MG[idx];
                    TR_MG(TP_SCALAR + idx, sign);
                }

                if (opp_f) {
                    int epsq = (c == WHITE) ? bb_lsb(opp_f) : bb_msb(opp_f);
                    int epr  = (c == WHITE) ? (epsq >> 3) : (7 - (epsq >> 3));
                    if (epr >= 2 && epr <= 4) {
                        int sp = STORM_PEN[epr];
                        if (KS_UNLIKELY(spec)) sp = (sp * 140) / 100;
                        ks_mg -= sp;
                        TR_MG(TP_STORM + epr, -sign);
                    }
                }
            }
            mg += sign * ks_mg;
        }

        if (king_att_cnt[opp] >= 2) {
            int w = king_att_wgt[opp];
            int pen = (w * w * 3) / 2;
            if (KS_UNLIKELY(spec)) {
                pen = (pen * 160) / 100;
                if (pen > 380) pen = 380;
            } else {
                if (pen > 240) pen = 240;
            }
            mg -= sign * pen;
            TR_FIX_MG(-sign * pen);
        } else if (KS_UNLIKELY(spec) && king_att_cnt[opp] == 1 && king_att_wgt[opp] >= 5) {
            mg -= sign * 24;
        }
    }

    /* 5. Lone-King Mop-Up */
    if (e->non_pawn_mat[BLACK] == 0 && bp == 0 && e->non_pawn_mat[WHITE] >= 500) {
        int m = king_mopup_bonus(wk, bk);
        eg += m;
        TR_FIX_EG(m);
    } else if (e->non_pawn_mat[WHITE] == 0 && wp == 0 && e->non_pawn_mat[BLACK] >= 500) {
        int m = king_mopup_bonus(bk, wk);
        eg -= m;
        TR_FIX_EG(-m);
    }

    /* 6. Tapered Interpolation (0..24) + Endgame Drawishness Scaling + 50-Move Scaling + Tempo */
    int ph = e->phase;
    if (ph > 24) ph = 24;
    if (ph < 0)  ph = 0;

    float eg_sc = 1.0f;
    if (ph == 2 && bb_popcount(e->bb[WHITE][PT_BISHOP]) == 1 &&
        bb_popcount(e->bb[BLACK][PT_BISHOP]) == 1 &&
        e->non_pawn_mat[WHITE] == SEE_PIECE_VAL[PT_BISHOP] &&
        e->non_pawn_mat[BLACK] == SEE_PIECE_VAL[PT_BISHOP]) {
        int wb_sq = bb_lsb(e->bb[WHITE][PT_BISHOP]);
        int bb_sq = bb_lsb(e->bb[BLACK][PT_BISHOP]);
        if ((((wb_sq >> 3) + (wb_sq & 7)) & 1) != (((bb_sq >> 3) + (bb_sq & 7)) & 1)) {
            eg = (eg * 55) / 100;
            eg_sc = 0.55f;
        }
    } else if (eg != 0) {
        uint8_t win  = (eg > 0) ? WHITE : BLACK;
        uint8_t lose = win ^ 1u;
        Bitboard win_p = e->bb[win][PT_PAWN];
        if (win_p == 0) {
            int npm_diff = e->non_pawn_mat[win] - e->non_pawn_mat[lose];
            if (e->non_pawn_mat[lose] == 0 && e->bb[win][PT_ROOK] == 0 &&
                e->bb[win][PT_QUEEN] == 0 && e->bb[win][PT_BISHOP] == 0 &&
                bb_popcount(e->bb[win][PT_KNIGHT]) == 2) {
                eg /= 8;
                eg_sc = 0.125f;
            } else if (npm_diff <= 350) {
                eg /= 4;
                eg_sc = 0.25f;
            }
        } else if (!bb_more_than_one(win_p) && e->non_pawn_mat[lose] >= 300 &&
                   e->non_pawn_mat[win] <= e->non_pawn_mat[lose] + 50) {
            eg = (eg * 75) / 100;
            eg_sc = 0.75f;
        }
    }
    (void)eg_sc;

    int score = (mg * ph + eg * (24 - ph)) / 24;
    if (e->halfmove_clock >= 20 && e->halfmove_clock < 100) {
        score = (score * (120 - e->halfmove_clock)) / 100;
    }
    if (e->halfmove_clock > 0 && e->halfmove_clock < 100 &&
        e->phase <= 8 && (score >= 600 || score <= -600)) {
        score = (score * (200 - e->halfmove_clock)) / 200;
    }
    int tempo_mg = (KS_UNLIKELY(spec) && ph >= 12) ? (SCALAR_MG[ES_TEMPO] + 10) : SCALAR_MG[ES_TEMPO];
    int tempo_eg = SCALAR_EG[ES_TEMPO];
    int tempo = (tempo_mg * ph + tempo_eg * (24 - ph)) / 24;
    score += (e->stm == WHITE) ? tempo : -tempo;
    TR_BOTH(TP_SCALAR + ES_TEMPO, (e->stm == WHITE) ? 1 : -1);

#ifdef KS_TEXEL_TRACE
    if (g_trace) {
        g_trace->phase    = ph;
        g_trace->eg_scale = eg_sc;
        g_trace->stm      = e->stm;
    }
#endif
    return (int16_t)((e->stm == WHITE) ? score : -score);
}
