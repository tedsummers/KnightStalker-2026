#define _POSIX_C_SOURCE 200809L
#include "endgame.h"
#include "knightstalker.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Built-in Exact 24 KB KPK Retrograde Bitbase + Pure Bitboard Endgame Recognizers
 * ============================================================================ */

enum KPKResult : uint8_t {
    KPK_INVALID = 0,
    KPK_UNKNOWN = 1,
    KPK_DRAW    = 2,
    KPK_WIN     = 4,
};

constexpr int KPK_STATES = 2 * 24 * 64 * 64;

static uint32_t       g_kpk_bits[KPK_STATES / 32];
static pthread_once_t g_kpk_once = PTHREAD_ONCE_INIT;

static inline int kpk_index(int us, int bk, int wk, int wp) {
    int p_rank = (wp >> 3) - 1;
    int p_file = wp & 7;
    int p_idx  = p_rank * 4 + p_file;
    return (((us * 24 + p_idx) * 64 + wk) * 64) + bk;
}

static inline int cheb_dist(int s1, int s2) {
    int dr = (s1 >> 3) - (s2 >> 3);
    int df = (s1 & 7) - (s2 & 7);
    if (dr < 0) dr = -dr;
    if (df < 0) df = -df;
    return dr > df ? dr : df;
}

static inline int manh_dist(int s1, int s2) {
    int dr = (s1 >> 3) - (s2 >> 3);
    int df = (s1 & 7) - (s2 & 7);
    if (dr < 0) dr = -dr;
    if (df < 0) df = -df;
    return dr + df;
}

static inline bool pawn_attacks_sq(int wp, int sq) {
    int wr = wp >> 3, wf = wp & 7;
    int sr = sq >> 3, sf = sq & 7;
    return (sr == wr + 1) && (sf == wf - 1 || sf == wf + 1);
}

static void build_kpk_bitbase(void) {
    uint8_t *tbl = (uint8_t *)calloc((size_t)KPK_STATES, 1);
    if (!tbl) return;

    static const int8_t kd_r[8] = { -1, -1, -1,  0, 0,  1, 1, 1 };
    static const int8_t kd_f[8] = { -1,  0,  1, -1, 1, -1, 0, 1 };

    for (int us = 0; us < 2; us++) {
        for (int pr = 1; pr <= 6; pr++) {
            for (int pf = 0; pf < 4; pf++) {
                int wp = pr * 8 + pf;
                for (int wk = 0; wk < 64; wk++) {
                    for (int bk = 0; bk < 64; bk++) {
                        int idx = kpk_index(us, bk, wk, wp);

                        if (wk == bk || wk == wp || bk == wp || cheb_dist(wk, bk) <= 1) {
                            tbl[idx] = KPK_INVALID;
                            continue;
                        }
                        if (us == 0 && pawn_attacks_sq(wp, bk)) {
                            tbl[idx] = KPK_INVALID;
                            continue;
                        }

                        if (us == 0) {
                            if (pr == 6) {
                                int promo_sq = wp + 8;
                                if (promo_sq != wk && promo_sq != bk &&
                                    (cheb_dist(bk, promo_sq) > 1 || cheb_dist(wk, promo_sq) == 1)) {
                                    tbl[idx] = KPK_WIN;
                                    continue;
                                }
                            }
                            tbl[idx] = KPK_UNKNOWN;
                        } else {
                            if (cheb_dist(bk, wp) == 1 && cheb_dist(wk, wp) > 1) {
                                tbl[idx] = KPK_DRAW;
                                continue;
                            }
                            bool has_legal = false;
                            int br = bk >> 3, bf = bk & 7;
                            for (int d = 0; d < 8; d++) {
                                int nr = br + kd_r[d], nf = bf + kd_f[d];
                                if (nr < 0 || nr > 7 || nf < 0 || nf > 7) continue;
                                int nbk = nr * 8 + nf;
                                if (cheb_dist(nbk, wk) <= 1 || nbk == wp || pawn_attacks_sq(wp, nbk)) continue;
                                has_legal = true;
                                break;
                            }
                            tbl[idx] = has_legal ? KPK_UNKNOWN : KPK_DRAW;
                        }
                    }
                }
            }
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (int us = 0; us < 2; us++) {
            for (int pr = 1; pr <= 6; pr++) {
                for (int pf = 0; pf < 4; pf++) {
                    int wp = pr * 8 + pf;
                    for (int wk = 0; wk < 64; wk++) {
                        int wr = wk >> 3, wf = wk & 7;
                        for (int bk = 0; bk < 64; bk++) {
                            int idx = kpk_index(us, bk, wk, wp);
                            if (tbl[idx] != KPK_UNKNOWN) continue;

                            if (us == 0) {
                                uint8_t acc = 0;
                                for (int d = 0; d < 8; d++) {
                                    int nr = wr + kd_r[d], nf = wf + kd_f[d];
                                    if (nr < 0 || nr > 7 || nf < 0 || nf > 7) continue;
                                    int nwk = nr * 8 + nf;
                                    if (nwk == wp || cheb_dist(nwk, bk) <= 1) continue;
                                    acc |= tbl[kpk_index(1, bk, nwk, wp)];
                                }
                                if (pr < 6) {
                                    int nwp = wp + 8;
                                    if (nwp != wk && nwp != bk) {
                                        acc |= tbl[kpk_index(1, bk, wk, nwp)];
                                        if (pr == 1) {
                                            int nwp2 = wp + 16;
                                            if (nwp2 != wk && nwp2 != bk) {
                                                acc |= tbl[kpk_index(1, bk, wk, nwp2)];
                                            }
                                        }
                                    }
                                }
                                if (acc & KPK_WIN) {
                                    tbl[idx] = KPK_WIN;
                                    changed = true;
                                } else if ((acc & KPK_UNKNOWN) == 0) {
                                    tbl[idx] = KPK_DRAW;
                                    changed = true;
                                }
                            } else {
                                uint8_t acc = 0;
                                int br = bk >> 3, bf = bk & 7;
                                for (int d = 0; d < 8; d++) {
                                    int nr = br + kd_r[d], nf = bf + kd_f[d];
                                    if (nr < 0 || nr > 7 || nf < 0 || nf > 7) continue;
                                    int nbk = nr * 8 + nf;
                                    if (cheb_dist(nbk, wk) <= 1 || nbk == wp || pawn_attacks_sq(wp, nbk)) continue;
                                    acc |= tbl[kpk_index(0, nbk, wk, wp)];
                                }
                                if (acc & KPK_DRAW) {
                                    tbl[idx] = KPK_DRAW;
                                    changed = true;
                                } else if ((acc & KPK_UNKNOWN) == 0) {
                                    tbl[idx] = KPK_WIN;
                                    changed = true;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    memset(g_kpk_bits, 0, sizeof(g_kpk_bits));
    for (int i = 0; i < KPK_STATES; i++) {
        if (tbl[i] == KPK_WIN) g_kpk_bits[i >> 5] |= (UINT32_C(1) << (i & 31));
    }
    free(tbl);
}

void endgame_init(void) {
    pthread_once(&g_kpk_once, build_kpk_bitbase);
}

bool kpk_is_win(int wk64, int bk64, int wp64, bool white_stm) {
    endgame_init();
    if ((wp64 & 7) >= 4) {
        wk64 ^= 7;
        bk64 ^= 7;
        wp64 ^= 7;
    }
    int pr = wp64 >> 3;
    if (pr < 1 || pr > 6) return false;
    int idx = kpk_index(white_stm ? 0 : 1, bk64, wk64, wp64);
    return (g_kpk_bits[idx >> 5] & (UINT32_C(1) << (idx & 31))) != 0;
}

/* Zero-loop Bitboard Endgame Recognizers */
bool endgame_eval(const Engine *e, int16_t *out_score) {
    int total = bb_popcount(e->occ_all);
    if (total > 4) return false;

    int wk = e->king_sq[WHITE];
    int bk = e->king_sq[BLACK];

    /* 1. Exact KPK (3 pieces total, 1 pawn) */
    if (total == 3 && (e->bb[WHITE][PT_PAWN] | e->bb[BLACK][PT_PAWN]) != 0) {
        uint8_t strong = (e->bb[WHITE][PT_PAWN] != 0) ? WHITE : BLACK;
        int sk = (strong == WHITE) ? wk : (bk ^ 56);
        int dk = (strong == WHITE) ? bk : (wk ^ 56);
        int sp = (strong == WHITE) ? bb_lsb(e->bb[WHITE][PT_PAWN])
                                   : (bb_lsb(e->bb[BLACK][PT_PAWN]) ^ 56);
        bool strong_stm = (e->stm == strong);

        if (!kpk_is_win(sk, dk, sp, strong_stm)) {
            *out_score = 0;
            return true;
        }
        int p_rank = sp >> 3;
        int k_rank = sk >> 3;
        int win_sc = 500 + p_rank * 55 + k_rank * 15
                   + (7 - cheb_dist(sk, sp)) * 10 + cheb_dist(dk, sp) * 6;
        *out_score = (int16_t)(strong_stm ? win_sc : -win_sc);
        return true;
    }

    if (total == 4) {
        for (uint8_t strong = 0; strong < 2; strong++) {
            uint8_t weak = strong ^ 1u;
            /* 2. KBNK (Bishop + Knight vs Lone King) */
            if (bb_popcount(e->occ[weak]) == 1 &&
                e->bb[strong][PT_KNIGHT] && e->bb[strong][PT_BISHOP]) {
                int bsq = bb_lsb(e->bb[strong][PT_BISHOP]);
                int light_sq = ((bsq >> 3) + (bsq & 7)) & 1;
                int sk = (strong == WHITE) ? wk : bk;
                int dk = (strong == WHITE) ? bk : wk;
                int c1 = light_sq ? SQ_A8 : SQ_A1;
                int c2 = light_sq ? SQ_H1 : SQ_H8;
                int d1 = manh_dist(dk, c1);
                int d2 = manh_dist(dk, c2);
                int corner_d = d1 < d2 ? d1 : d2;

                int win_sc = 650 + (14 - corner_d) * 35 + (14 - manh_dist(sk, dk)) * 12;
                *out_score = (int16_t)((e->stm == strong) ? win_sc : -win_sc);
                return true;
            }

            /* 3. KBPK wrong-colored rook pawn draw */
            if (bb_popcount(e->occ[weak]) == 1 &&
                e->bb[strong][PT_PAWN] && e->bb[strong][PT_BISHOP]) {
                int psq = bb_lsb(e->bb[strong][PT_PAWN]);
                int pf  = psq & 7;
                if (pf == 0 || pf == 7) {
                    int promo_sq = (strong == WHITE) ? (56 + pf) : pf;
                    int bsq = bb_lsb(e->bb[strong][PT_BISHOP]);
                    int promo_color  = ((promo_sq >> 3) + (promo_sq & 7)) & 1;
                    int bishop_color = ((bsq >> 3) + (bsq & 7)) & 1;
                    if (promo_color != bishop_color) {
                        int dk = (strong == WHITE) ? bk : wk;
                        if (cheb_dist(dk, promo_sq) <= 1) {
                            *out_score = 0;
                            return true;
                        }
                    }
                }
            }

            /* 4. KQKP 7th-rank rook/bishop pawn draw recognition */
            if (e->bb[strong][PT_QUEEN] && e->bb[weak][PT_PAWN]) {
                int psq = bb_lsb(e->bb[weak][PT_PAWN]);
                int pr = psq >> 3, pf = psq & 7;
                bool on_7th = (weak == WHITE) ? (pr == 6) : (pr == 1);
                if (on_7th && (pf == 0 || pf == 2 || pf == 5 || pf == 7)) {
                    int promo_sq = (weak == WHITE) ? (56 + pf) : pf;
                    int sk = (strong == WHITE) ? wk : bk;
                    int dk = (strong == WHITE) ? bk : wk;
                    if (cheb_dist(dk, promo_sq) <= 1 && cheb_dist(sk, promo_sq) >= 4) {
                        int sc = 15;
                        *out_score = (int16_t)((e->stm == strong) ? sc : -sc);
                        return true;
                    }
                }
            }
        }
    }

    return false;
}
