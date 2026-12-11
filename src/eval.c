#include "knightstalker.h"

/* ============================================================================
 * Pure 64-Square Bitboard Tapered Evaluation (PeSTO MG/EG + Bitboard Structure)
 * ============================================================================ */

static const int16_t MAT_MG[6] = {  82, 337, 365, 477, 1025, 0 };
static const int16_t MAT_EG[6] = {  94, 281, 297, 512,  936, 0 };

static const int16_t MG_PST[6][64] = {
    /* Pawn MG */
    {
          0,   0,   0,   0,   0,   0,  0,   0,
        -35,  -1, -20, -23, -15,  24, 38, -22,
        -26,  -4,  -4, -10,   3,   3, 33, -12,
        -27,  -2,  -5,  12,  17,   6, 10, -25,
        -14,  13,   6,  21,  23,  12, 17, -23,
         -6,   7,  26,  31,  65,  56, 25, -20,
         98, 134,  61,  95,  68, 126, 34, -11,
          0,   0,   0,   0,   0,   0,  0,   0,
    },
    /* Knight MG */
    {
       -105, -21, -58, -33, -17, -28, -19, -23,
        -29, -53, -12,  -3,  -1,  18, -14, -19,
        -23,  -9,  12,  10,  19,  17,  25, -16,
        -13,   4,  16,  13,  28,  19,  21,  -8,
         -9,  17,  19,  53,  37,  69,  18,  22,
        -47,  60,  37,  65,  84, 129,  73,  44,
        -73, -41,  72,  36,  23,  62,   7, -17,
       -167, -89, -34, -49,  61, -97, -15,-107,
    },
    /* Bishop MG */
    {
        -33,  -3, -14, -21, -13, -12, -39, -21,
          4,  15,  16,   0,   7,  21,  33,   1,
          0,  15,  15,  15,  14,  27,  18,  10,
         -6,  13,  13,  26,  34,  12,  10,   4,
         -4,   5,  19,  50,  37,  37,   7,  -2,
        -16,  37,  43,  40,  35,  50,  37,  -2,
        -26,  16, -18, -13,  30,  59,  18, -47,
        -29,   4, -82, -37, -25, -42,   7,  -8,
    },
    /* Rook MG */
    {
        -19, -13,   1,  17,  16,   7, -37, -26,
        -44, -16, -20,  -9,  -1,  11,  -6, -71,
        -45, -25, -16, -17,   3,   0,  -5, -33,
        -36, -26, -12,  -1,   9,  -7,   6, -23,
        -24, -11,   7,  26,  24,  35,  -8, -20,
         -5,  19,  26,  36,  17,  45,  61,  16,
         27,  32,  58,  62,  80,  67,  26,  44,
         32,  42,  32,  51,  63,   9,  31,  43,
    },
    /* Queen MG */
    {
         -1, -18,  -9,  10, -15, -25, -31, -50,
        -35,  -8,  11,   2,   8,  15,  -3,   1,
        -14,   2, -11,  -2,  -5,   2,  14,   5,
         -9, -26,  -9, -10,  -2,  -4,   3,  -3,
        -27, -27, -16, -16,  -1,  17,  -2,   1,
        -13, -17,   7,   8,  29,  56,  47,  57,
        -24, -39,  -5,   1, -16,  57,  28,  54,
        -28,   0,  29,  12,  59,  44,  43,  45,
    },
    /* King MG */
    {
        -15,  36,  12, -54,   8, -28,  24,  14,
          1,   7,  -8, -64, -43, -16,   9,   8,
        -14, -14, -22, -46, -44, -30, -15, -27,
        -49,  -1, -27, -39, -46, -44, -33, -51,
        -17, -20, -12, -27, -30, -25, -14, -36,
         -9,  24,   2, -16, -20,   6,  22, -22,
         29,  -1, -20,  -7,  -8,  -4, -38, -29,
        -65,  23,  16, -15, -56, -34,   2,  13,
    },
};

static const int16_t EG_PST[6][64] = {
    /* Pawn EG */
    {
          0,   0,   0,   0,   0,   0,   0,   0,
         13,   8,   8,  10,  13,   0,   2,  -7,
          4,   7,  -6,   1,   0,  -5,  -1,  -8,
         13,   9,  -3,  -7,  -7,  -8,   3,  -1,
         32,  24,  13,   5,  -2,   4,  17,  17,
         94, 100,  85,  67,  56,  53,  82,  84,
        178, 173, 158, 134, 147, 132, 165, 187,
          0,   0,   0,   0,   0,   0,   0,   0,
    },
    /* Knight EG */
    {
        -29, -51, -23, -15, -22, -18, -50, -64,
        -42, -20, -10,  -5,  -2, -20, -23, -44,
        -23,  -3,  -1,  15,  10,  -3, -20, -22,
        -18,  -6,  16,  25,  16,  17,   4, -18,
        -17,   3,  22,  22,  22,  11,   8, -18,
        -24, -20,  10,   9,  -1,  -9, -19, -41,
        -25,  -8, -25,  -2,  -9, -25, -24, -52,
        -58, -38, -13, -28, -31, -27, -63, -99,
    },
    /* Bishop EG */
    {
        -23,  -9, -23,  -5,  -9, -16,  -5, -17,
        -14, -18,  -7,  -1,   4,  -9, -15, -27,
        -12,  -3,   8,  10,  13,   3,  -7, -15,
         -6,   3,  13,  19,   7,  10,  -3,  -9,
         -3,   9,  12,   9,  14,  10,   3,   2,
          2,  -8,   0,  -1,  -2,   6,   0,   4,
         -8,  -4,   7, -12,  -3, -13,  -4, -14,
        -14, -21, -11,  -8,  -7,  -9, -17, -24,
    },
    /* Rook EG */
    {
         -9,   2,   3,  -1,  -5, -13,   4, -20,
         -6,  -6,   0,   2,  -9,  -9, -11,  -3,
         -4,   0,  -5,  -1,  -7, -12,  -8, -16,
          3,   5,   8,   4,  -5,  -6,  -8, -11,
          4,   3,  13,   1,   2,   1,  -1,   2,
          7,   7,   7,   5,   4,  -3,  -5,  -3,
         11,  13,  13,  11,  -3,   3,   8,   3,
         13,  10,  18,  15,  12,  12,   8,   5,
    },
    /* Queen EG */
    {
        -33, -28, -22, -43,  -5, -32, -20, -41,
        -22, -23, -30, -16, -16, -23, -36, -32,
        -16, -27,  15,   6,   9,  17,  10,   5,
        -18,  28,  19,  47,  31,  34,  39,  23,
          3,  22,  24,  45,  57,  40,  57,  36,
        -20,   6,   9,  49,  47,  35,  19,   9,
        -17,  20,  32,  41,  58,  25,  30,   0,
         -9,  22,  22,  27,  27,  19,  10,  20,
    },
    /* King EG */
    {
        -53, -34, -21, -11, -28, -14, -24, -43,
        -27, -11,   4,  13,  14,   4,  -5, -17,
        -19,  -3,  11,  21,  23,  16,   7,  -9,
        -18,  -4,  21,  24,  27,  23,   9, -11,
         -8,  22,  24,  27,  26,  33,  26,   3,
         10,  17,  23,  15,  20,  45,  44,  13,
        -12,  17,  14,  17,  17,  38,  23,  11,
        -74, -35, -18, -18, -11,  15,   4, -17,
    },
};

static const int16_t PASSED_MG[8]    = { 0,  4,  8, 14, 28, 52,  85, 0 };
static const int16_t PASSED_EG[8]    = { 0,  8, 14, 24, 44, 78, 130, 0 };
static const int16_t CONNECTED_MG[8] = { 0,  3,  6,  9, 14, 22,  32, 0 };
static const int16_t CONNECTED_EG[8] = { 0,  2,  4,  7, 12, 20,  30, 0 };
static const int16_t CANDIDATE_MG[8] = { 0,  0,  2,  5, 10, 18,   0, 0 };
static const int16_t CANDIDATE_EG[8] = { 0,  0,  4,  8, 16, 28,   0, 0 };
static const int16_t STORM_PEN[5]    = { 0,  0, 14,  8,  3 };

static inline int chebyshev_dist(int s1, int s2) {
    int dr = (s1 >> 3) - (s2 >> 3); if (dr < 0) dr = -dr;
    int df = (s1 & 7)  - (s2 & 7);  if (df < 0) df = -df;
    return (dr > df) ? dr : df;
}

static inline int bb_msb(Bitboard b) {
    return 63 - __builtin_clzll(b);
}

static const int16_t MOB_N_MG[9]  = { -20, -10, -4,  2,  8, 14, 19, 24, 28 };
static const int16_t MOB_N_EG[9]  = { -24, -12, -4,  2,  8, 14, 18, 22, 24 };
static const int16_t MOB_B_MG[14] = { -22, -12, -4,  2,  8, 14, 20, 25, 30, 34, 37, 40, 42, 44 };
static const int16_t MOB_B_EG[14] = { -26, -14, -4,  4, 10, 16, 22, 28, 33, 37, 40, 42, 44, 46 };
static const int16_t MOB_R_MG[15] = { -16, -10, -4,  0,  4,  8, 12, 16, 20, 24, 27, 30, 33, 35, 37 };
static const int16_t MOB_R_EG[15] = { -22, -12, -4,  2,  8, 14, 20, 26, 32, 37, 41, 45, 48, 50, 52 };
static const int16_t MOB_Q_MG[28] = {
    -15, -10, -6, -2, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18,
     20,  22, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35
};
static const int16_t MOB_Q_EG[28] = {
    -20, -14, -8, -4, 0, 4, 8, 12, 16, 20, 24, 28, 32, 36,
     39,  42, 45, 48, 50, 52, 54, 56, 58, 60, 62, 63, 64, 65
};

static inline int16_t king_mopup_bonus(int win_k, int lose_k) {
    int lr = lose_k >> 3, lf = lose_k & 7;
    int cd_r = (lr < 4) ? (3 - lr) : (lr - 4);
    int cd_f = (lf < 4) ? (3 - lf) : (lf - 4);
    int center_dist = cd_r + cd_f;
    int dr = (win_k >> 3) - lr; if (dr < 0) dr = -dr;
    int df = (win_k & 7)  - lf; if (df < 0) df = -df;
    return (int16_t)(center_dist * 14 + (14 - (dr + df)) * 5);
}

/* Cached Bitboard Pawn Structure Evaluation (4096-entry per-thread pawn hash table) */
static void eval_pawns_bb(Engine *e, int *out_mg, int *out_eg, Bitboard passed_bb[2]) {
    uint64_t ph = e->pawn_hash;
    PawnHashEntry *entry = &e->pawn_tt[ph & PAWN_HASH_MASK];
    if (entry->key == ph && ph != 0) {
        *out_mg += entry->mg;
        *out_eg += entry->eg;
        passed_bb[0] = entry->passed_bb[0];
        passed_bb[1] = entry->passed_bb[1];
        return;
    }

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
            mg -= 12; eg -= 22;
        }
        if (isolated) {
            mg -= half_open ? 16 : 12;
            eg -= 16;
        } else if (!defended && !phalanx && (wp & ADJ_FILES_BB[f] & ranks_le) == 0) {
            /* Backward pawn: no friendly pawn behind/beside on adjacent files,
             * and stop square is controlled by an enemy pawn */
            Bitboard stop_bb = sq_bb(sq + 8);
            if (bp_att & stop_bb) {
                mg -= half_open ? 12 : 7;
                eg -= 10;
            }
        }

        if (defended || phalanx) {
            mg += CONNECTED_MG[r];
            eg += CONNECTED_EG[r];
        }

        /* True passed pawn vs Candidate passed pawn */
        if ((PASSED_MASK[WHITE][sq] & bp) == 0 && !doubled) {
            mg += PASSED_MG[r];
            eg += PASSED_EG[r];
            if (defended) { mg += 10; eg += 18; }
            pbb[WHITE] |= sbb;
        } else if (!doubled && (bp & file_ahead) == 0) {
            int helpers  = bb_popcount(wp & ADJ_FILES_BB[f] & ranks_le);
            int sentries = bb_popcount(bp & ADJ_FILES_BB[f] & ranks_gt);
            if (helpers >= sentries && helpers > 0) {
                mg += CANDIDATE_MG[r];
                eg += CANDIDATE_EG[r];
            }
        }
    }

    /* Black pawns */
    b = bp;
    while (b) {
        int sq = bb_pop_lsb(&b);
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
            mg += 12; eg += 22;
        }
        if (isolated) {
            mg += half_open ? 16 : 12;
            eg += 16;
        } else if (!defended && !phalanx && (bp & ADJ_FILES_BB[f] & ranks_ge) == 0) {
            Bitboard stop_bb = sq_bb(sq - 8);
            if (wp_att & stop_bb) {
                mg += half_open ? 12 : 7;
                eg += 10;
            }
        }

        if (defended || phalanx) {
            mg -= CONNECTED_MG[rel_r];
            eg -= CONNECTED_EG[rel_r];
        }

        if ((PASSED_MASK[BLACK][sq] & wp) == 0 && !doubled) {
            mg -= PASSED_MG[rel_r];
            eg -= PASSED_EG[rel_r];
            if (defended) { mg -= 10; eg -= 18; }
            pbb[BLACK] |= sbb;
        } else if (!doubled && (wp & file_ahead) == 0) {
            int helpers  = bb_popcount(bp & ADJ_FILES_BB[f] & ranks_ge);
            int sentries = bb_popcount(wp & ADJ_FILES_BB[f] & ranks_lt);
            if (helpers >= sentries && helpers > 0) {
                mg -= CANDIDATE_MG[rel_r];
                eg -= CANDIDATE_EG[rel_r];
            }
        }
    }

    /* Connected passed pawns bonus (adjacent files both have passed pawns) */
    Bitboard wconn = pbb[WHITE] & (shift_east(pbb[WHITE]) | shift_west(pbb[WHITE]));
    while (wconn) {
        int r = bb_pop_lsb(&wconn) >> 3;
        mg += r * 2;
        eg += r * 4;
    }
    Bitboard bconn = pbb[BLACK] & (shift_east(pbb[BLACK]) | shift_west(pbb[BLACK]));
    while (bconn) {
        int rel_r = 7 - (bb_pop_lsb(&bconn) >> 3);
        mg -= rel_r * 2;
        eg -= rel_r * 4;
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
        if (endgame_eval(e, &eg_override)) return eg_override;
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

    /* 2. Cached Bitboard Pawn Structure */
    Bitboard passed_bb[2] = { 0, 0 };
    eval_pawns_bb(e, &mg, &eg, passed_bb);

    /* Pawn material & PSTs (softened MG pawn weight in SpeculativeMode) */
    int pawn_mat_mg = KS_UNLIKELY(spec) ? (MAT_MG[PT_PAWN] - 18) : MAT_MG[PT_PAWN];
    Bitboard b = wp;
    while (b) {
        int sq = bb_pop_lsb(&b);
        mg += pawn_mat_mg + MG_PST[PT_PAWN][sq];
        eg += MAT_EG[PT_PAWN] + EG_PST[PT_PAWN][sq];
    }
    b = bp;
    while (b) {
        int sq = bb_pop_lsb(&b);
        int psq = sq ^ 56;
        mg -= pawn_mat_mg + MG_PST[PT_PAWN][psq];
        eg -= MAT_EG[PT_PAWN] + EG_PST[PT_PAWN][psq];
    }

    /* King PSTs */
    mg += MG_PST[PT_KING][wk] - MG_PST[PT_KING][bk ^ 56];
    eg += EG_PST[PT_KING][wk] - EG_PST[PT_KING][bk ^ 56];

    /* 3. Piece Material, PSTs, Safe Bitboard Mobility, Outposts, Rook Files & King Attacks */
    for (uint8_t c = 0; c < 2; c++) {
        uint8_t opp = c ^ 1u;
        int sign = (c == WHITE) ? 1 : -1;
        Bitboard own_p  = (c == WHITE) ? wp : bp;
        Bitboard opp_p  = (c == WHITE) ? bp : wp;
        Bitboard own_pa = (c == WHITE) ? wp_att : bp_att;
        Bitboard opp_pa = (c == WHITE) ? bp_att : wp_att;
        Bitboard safe_mob = ~(e->occ[c] | opp_pa);
        Bitboard opp_kz   = king_zone[opp];

        /* Knights */
        b = e->bb[c][PT_KNIGHT];
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            mg += sign * (MAT_MG[PT_KNIGHT] + MG_PST[PT_KNIGHT][psq]);
            eg += sign * (MAT_EG[PT_KNIGHT] + EG_PST[PT_KNIGHT][psq]);

            Bitboard att = KNIGHT_ATT[sq];
            int mob = bb_popcount(att & safe_mob);
            mob_mg_acc += sign * MOB_N_MG[mob];
            eg += sign * MOB_N_EG[mob];
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 2; }

            /* Supported Knight Outpost on ranks 4-6 (rel_r 3..5) */
            int rel_r = (c == WHITE) ? (sq >> 3) : (7 - (sq >> 3));
            if (rel_r >= 3 && rel_r <= 5 && (OUTPOST_MASK[c][sq] & opp_p) == 0) {
                int bonus = (own_pa & sq_bb(sq)) ? 26 : 12;
                mg += sign * bonus;
                eg += sign * (bonus / 2);
            }
        }

        /* Bishops */
        b = e->bb[c][PT_BISHOP];
        bool has_bpair = bb_more_than_one(b);
        if (has_bpair) {
            mg += sign * 30;
            eg += sign * 48;
        }
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            mg += sign * (MAT_MG[PT_BISHOP] + MG_PST[PT_BISHOP][psq]);
            eg += sign * (MAT_EG[PT_BISHOP] + EG_PST[PT_BISHOP][psq]);

            Bitboard att = bishop_attacks(sq, occ);
            int mob = bb_popcount(att & safe_mob);
            if (mob > 13) mob = 13;
            mob_mg_acc += sign * MOB_B_MG[mob];
            eg += sign * MOB_B_EG[mob];
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 2; }

            /* Bad bishop: own pawns blocking the single bishop's color complex */
            if (!has_bpair) {
                Bitboard color_bb = (((sq >> 3) + (sq & 7)) & 1)
                    ? UINT64_C(0x55AA55AA55AA55AA)
                    : UINT64_C(0xAA55AA55AA55AA55);
                int same_p = bb_popcount(own_p & color_bb);
                mg -= sign * (same_p * 3);
                eg -= sign * (same_p * 5);
            }
        }

        /* Rooks */
        b = e->bb[c][PT_ROOK];
        while (b) {
            int sq  = bb_pop_lsb(&b);
            int psq = (c == WHITE) ? sq : (sq ^ 56);
            int f   = sq & 7;
            int rel_r = (c == WHITE) ? (sq >> 3) : (7 - (sq >> 3));
            mg += sign * (MAT_MG[PT_ROOK] + MG_PST[PT_ROOK][psq]);
            eg += sign * (MAT_EG[PT_ROOK] + EG_PST[PT_ROOK][psq]);

            Bitboard att = rook_attacks(sq, occ);
            int mob = bb_popcount(att & safe_mob);
            if (mob > 14) mob = 14;
            mob_mg_acc += sign * MOB_R_MG[mob];
            eg += sign * MOB_R_EG[mob];
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 3; }

            /* Connected rooks */
            if (att & e->bb[c][PT_ROOK]) {
                mg += sign * 6;
                eg += sign * 4;
            }

            /* Open / semi-open file & 7th rank */
            if ((FILE_BB[f] & own_p) == 0) {
                if ((FILE_BB[f] & opp_p) == 0) { mg += sign * 22; eg += sign * 12; }
                else                            { mg += sign * 12; eg += sign * 6;  }
            }
            if (rel_r == 6) {
                int opp_kr = (c == WHITE) ? (bk >> 3) : (7 - (wk >> 3));
                if (opp_kr == 7 || (opp_p & RANK_BB[(c == WHITE) ? 6 : 1])) {
                    mg += sign * 18;
                    eg += sign * 28;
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

            Bitboard att = queen_attacks(sq, occ);
            int mob = bb_popcount(att & safe_mob);
            if (mob > 27) mob = 27;
            mob_mg_acc += sign * MOB_Q_MG[mob];
            eg += sign * MOB_Q_EG[mob];
            if (att & opp_kz) { king_att_cnt[c]++; king_att_wgt[c] += 5; }
        }
    }

    mg += KS_UNLIKELY(spec) ? ((mob_mg_acc * 135) / 100) : mob_mg_acc;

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

                /* Rook behind / in front of passed pawn */
                if (e->bb[c][PT_ROOK] & rear_span) {
                    mg += sign * 8;
                    eg += sign * 22;
                } else if (e->bb[c][PT_ROOK] & front_span) {
                    eg += sign * 6;
                }
                if (e->bb[opp][PT_ROOK] & rear_span) {
                    mg -= sign * 4;
                    eg -= sign * 16;
                }

                if (rel_r >= 3) {
                    int rw = rel_r - 2;
                    bool blockaded = (e->occ[opp] & stop_bb) != 0;

                    /* King proximity (EG) — reduced when passer is already blockaded */
                    int own_d = chebyshev_dist(own_k, stop_sq);
                    int opp_d = chebyshev_dist(opp_k, stop_sq);
                    int kprox = (opp_d * 3 - own_d * 2) * rw;
                    eg += sign * (blockaded ? (kprox / 2) : kprox);

                    /* Blockaded vs Free-to-advance */
                    if (blockaded) {
                        /* Discount half the static passed bonus when enemy piece/king blockades stop square */
                        mg -= sign * (PASSED_MG[rel_r] / 2);
                        eg -= sign * (PASSED_EG[rel_r] / 2);
                    } else if ((occ & stop_bb) == 0 && (opp_pa & stop_bb) == 0) {
                        mg += sign * (rw * 2);
                        eg += sign * (rw * 5);
                        if ((front_span & e->occ[opp]) == 0) {
                            eg += sign * (rw * 4);
                        }
                    }
                }

                /* Rule of the Square (unstoppable pawn in pawn endgames) */
                if (e->non_pawn_mat[opp] == 0 && (front_span & occ) == 0) {
                    int promo_sq = (c == WHITE) ? (56 + f) : f;
                    int steps = (7 - rel_r) - (rel_r == 1 ? 1 : 0);
                    int opp_kd = chebyshev_dist(opp_k, promo_sq) - (e->stm == opp ? 1 : 0);
                    if (steps < opp_kd) {
                        eg += sign * (280 + rel_r * 25);
                    }
                }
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
                    if (pr == 1)      ks_mg += 14;
                    else if (pr == 2) ks_mg += 7;
                    else              ks_mg -= 10;
                } else {
                    ks_mg -= (opp_f == 0) ? 18 : 12;
                }

                /* Enemy pawn storm on castled king's 3 files */
                if (opp_f) {
                    int epsq = (c == WHITE) ? bb_lsb(opp_f) : bb_msb(opp_f);
                    int epr  = (c == WHITE) ? (epsq >> 3) : (7 - (epsq >> 3));
                    if (epr >= 2 && epr <= 4) {
                        int sp = STORM_PEN[epr];
                        if (KS_UNLIKELY(spec)) sp = (sp * 140) / 100;
                        ks_mg -= sp;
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
        } else if (KS_UNLIKELY(spec) && king_att_cnt[opp] == 1 && king_att_wgt[opp] >= 5) {
            /* Reward early queen pressure on the enemy king zone in SpeculativeMode */
            mg -= sign * 24;
        }
    }

    /* 5. Lone-King Mop-Up */
    if (e->non_pawn_mat[BLACK] == 0 && bp == 0 && e->non_pawn_mat[WHITE] >= 500) {
        eg += king_mopup_bonus(wk, bk);
    } else if (e->non_pawn_mat[WHITE] == 0 && wp == 0 && e->non_pawn_mat[BLACK] >= 500) {
        eg -= king_mopup_bonus(bk, wk);
    }

    /* 6. Tapered Interpolation (0..24) + Endgame Drawishness Scaling + 50-Move Scaling + Tempo */
    int ph = e->phase;
    if (ph > 24) ph = 24;
    if (ph < 0)  ph = 0;

    if (ph == 2 && bb_popcount(e->bb[WHITE][PT_BISHOP]) == 1 &&
        bb_popcount(e->bb[BLACK][PT_BISHOP]) == 1 &&
        e->non_pawn_mat[WHITE] == SEE_PIECE_VAL[PT_BISHOP] &&
        e->non_pawn_mat[BLACK] == SEE_PIECE_VAL[PT_BISHOP]) {
        int wb_sq = bb_lsb(e->bb[WHITE][PT_BISHOP]);
        int bb_sq = bb_lsb(e->bb[BLACK][PT_BISHOP]);
        if ((((wb_sq >> 3) + (wb_sq & 7)) & 1) != (((bb_sq >> 3) + (bb_sq & 7)) & 1)) {
            eg = (eg * 55) / 100;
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
                /* KNN vs K(P*) is a theoretical draw */
                eg /= 8;
            } else if (npm_diff <= 350) {
                /* Pawnless minor-up or exchange-up endgames (KR vs KB/KN, etc.) are drawish */
                eg /= 4;
            }
        } else if (!bb_more_than_one(win_p) && e->non_pawn_mat[lose] >= 300 &&
                   e->non_pawn_mat[win] <= e->non_pawn_mat[lose] + 50) {
            eg = (eg * 75) / 100;
        }
    }

    int score = (mg * ph + eg * (24 - ph)) / 24;
    if (e->halfmove_clock >= 20 && e->halfmove_clock < 100) {
        score = (score * (120 - e->halfmove_clock)) / 100;
    }
    int tempo = (KS_UNLIKELY(spec) && ph >= 12) ? 22 : 12;
    score += (e->stm == WHITE) ? tempo : -tempo;
    return (int16_t)((e->stm == WHITE) ? score : -score);
}
