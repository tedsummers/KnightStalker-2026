#include "knightstalker.h"

static inline int emit_promos(Move *out, int n, int from, int to, bool is_cap) {
    if (is_cap) {
        out[n++] = make_move(from, to, MF_PROMO_CAP_Q);
        out[n++] = make_move(from, to, MF_PROMO_CAP_N);
        out[n++] = make_move(from, to, MF_PROMO_CAP_R);
        out[n++] = make_move(from, to, MF_PROMO_CAP_B);
    } else {
        out[n++] = make_move(from, to, MF_PROMO_Q);
        out[n++] = make_move(from, to, MF_PROMO_N);
        out[n++] = make_move(from, to, MF_PROMO_R);
        out[n++] = make_move(from, to, MF_PROMO_B);
    }
    return n;
}

/* Generate all pseudo-legal captures, en passant, and promotions */
int gen_captures(const Engine *e, Move *out) {
    int n = 0;
    uint8_t us  = e->stm;
    uint8_t opp = us ^ 1u;
    Bitboard enemy = e->occ[opp];
    Bitboard occ   = e->occ_all;
    Bitboard pawns = e->bb[us][PT_PAWN];

    if (us == WHITE) {
        Bitboard rank7 = pawns & RANK_BB[6];
        Bitboard other = pawns & ~RANK_BB[6];

        /* Promotions (push & captures) */
        if (KS_UNLIKELY(rank7 != 0)) {
            Bitboard push = (rank7 << 8) & ~occ;
            while (push) {
                int to = bb_pop_lsb(&push);
                n = emit_promos(out, n, to - 8, to, false);
            }
            Bitboard cap_l = ((rank7 & ~FILE_BB[0]) << 7) & enemy;
            while (cap_l) {
                int to = bb_pop_lsb(&cap_l);
                n = emit_promos(out, n, to - 7, to, true);
            }
            Bitboard cap_r = ((rank7 & ~FILE_BB[7]) << 9) & enemy;
            while (cap_r) {
                int to = bb_pop_lsb(&cap_r);
                n = emit_promos(out, n, to - 9, to, true);
            }
        }

        /* Non-promotion pawn captures */
        Bitboard cap_l = ((other & ~FILE_BB[0]) << 7) & enemy;
        while (cap_l) {
            int to = bb_pop_lsb(&cap_l);
            out[n++] = make_move(to - 7, to, MF_CAP);
        }
        Bitboard cap_r = ((other & ~FILE_BB[7]) << 9) & enemy;
        while (cap_r) {
            int to = bb_pop_lsb(&cap_r);
            out[n++] = make_move(to - 9, to, MF_CAP);
        }
    } else {
        Bitboard rank2 = pawns & RANK_BB[1];
        Bitboard other = pawns & ~RANK_BB[1];

        if (KS_UNLIKELY(rank2 != 0)) {
            Bitboard push = (rank2 >> 8) & ~occ;
            while (push) {
                int to = bb_pop_lsb(&push);
                n = emit_promos(out, n, to + 8, to, false);
            }
            Bitboard cap_l = ((rank2 & ~FILE_BB[0]) >> 9) & enemy;
            while (cap_l) {
                int to = bb_pop_lsb(&cap_l);
                n = emit_promos(out, n, to + 9, to, true);
            }
            Bitboard cap_r = ((rank2 & ~FILE_BB[7]) >> 7) & enemy;
            while (cap_r) {
                int to = bb_pop_lsb(&cap_r);
                n = emit_promos(out, n, to + 7, to, true);
            }
        }

        Bitboard cap_l = ((other & ~FILE_BB[0]) >> 9) & enemy;
        while (cap_l) {
            int to = bb_pop_lsb(&cap_l);
            out[n++] = make_move(to + 9, to, MF_CAP);
        }
        Bitboard cap_r = ((other & ~FILE_BB[7]) >> 7) & enemy;
        while (cap_r) {
            int to = bb_pop_lsb(&cap_r);
            out[n++] = make_move(to + 7, to, MF_CAP);
        }
    }

    /* En passant */
    if (KS_UNLIKELY(e->ep_sq < 64u)) {
        Bitboard ep_att = PAWN_ATT[opp][e->ep_sq] & pawns;
        while (ep_att) {
            int from = bb_pop_lsb(&ep_att);
            out[n++] = make_move(from, e->ep_sq, MF_EP);
        }
    }

    /* Piece captures */
    Bitboard knights = e->bb[us][PT_KNIGHT];
    while (knights) {
        int from = bb_pop_lsb(&knights);
        Bitboard att = KNIGHT_ATT[from] & enemy;
        while (att) out[n++] = make_move(from, bb_pop_lsb(&att), MF_CAP);
    }

    Bitboard bishops = e->bb[us][PT_BISHOP] | e->bb[us][PT_QUEEN];
    while (bishops) {
        int from = bb_pop_lsb(&bishops);
        Bitboard att = bishop_attacks(from, occ) & enemy;
        while (att) out[n++] = make_move(from, bb_pop_lsb(&att), MF_CAP);
    }

    Bitboard rooks = e->bb[us][PT_ROOK] | e->bb[us][PT_QUEEN];
    while (rooks) {
        int from = bb_pop_lsb(&rooks);
        Bitboard att = rook_attacks(from, occ) & enemy;
        while (att) out[n++] = make_move(from, bb_pop_lsb(&att), MF_CAP);
    }

    int ksq = e->king_sq[us];
    Bitboard katt = KING_ATT[ksq] & enemy;
    while (katt) out[n++] = make_move(ksq, bb_pop_lsb(&katt), MF_CAP);

    return n;
}

/* Generate all pseudo-legal quiet moves (non-promo pushes, double pushes, castling, quiet pieces) */
int gen_quiets(const Engine *e, Move *out) {
    int n = 0;
    uint8_t us  = e->stm;
    uint8_t opp = us ^ 1u;
    Bitboard occ   = e->occ_all;
    Bitboard empty = ~occ;
    Bitboard pawns = e->bb[us][PT_PAWN];

    if (us == WHITE) {
        Bitboard p_no7 = pawns & ~RANK_BB[6];
        Bitboard push1 = (p_no7 << 8) & empty;
        Bitboard push2 = ((push1 & RANK_BB[2]) << 8) & empty;
        while (push1) {
            int to = bb_pop_lsb(&push1);
            out[n++] = make_move(to - 8, to, MF_QUIET);
        }
        while (push2) {
            int to = bb_pop_lsb(&push2);
            out[n++] = make_move(to - 16, to, MF_DOUBLE_PUSH);
        }

        /* White castling */
        if (e->castling & (CR_WK | CR_WQ)) {
            if ((e->castling & CR_WK) &&
                (occ & (sq_bb(SQ_F1) | sq_bb(SQ_G1))) == 0 &&
                !is_square_attacked(e, SQ_E1, BLACK) &&
                !is_square_attacked(e, SQ_F1, BLACK) &&
                !is_square_attacked(e, SQ_G1, BLACK)) {
                out[n++] = make_move(SQ_E1, SQ_G1, MF_CASTLE_K);
            }
            if ((e->castling & CR_WQ) &&
                (occ & (sq_bb(SQ_B1) | sq_bb(SQ_C1) | sq_bb(SQ_D1))) == 0 &&
                !is_square_attacked(e, SQ_E1, BLACK) &&
                !is_square_attacked(e, SQ_D1, BLACK) &&
                !is_square_attacked(e, SQ_C1, BLACK)) {
                out[n++] = make_move(SQ_E1, SQ_C1, MF_CASTLE_Q);
            }
        }
    } else {
        Bitboard p_no2 = pawns & ~RANK_BB[1];
        Bitboard push1 = (p_no2 >> 8) & empty;
        Bitboard push2 = ((push1 & RANK_BB[5]) >> 8) & empty;
        while (push1) {
            int to = bb_pop_lsb(&push1);
            out[n++] = make_move(to + 8, to, MF_QUIET);
        }
        while (push2) {
            int to = bb_pop_lsb(&push2);
            out[n++] = make_move(to + 16, to, MF_DOUBLE_PUSH);
        }

        /* Black castling */
        if (e->castling & (CR_BK | CR_BQ)) {
            if ((e->castling & CR_BK) &&
                (occ & (sq_bb(SQ_F8) | sq_bb(SQ_G8))) == 0 &&
                !is_square_attacked(e, SQ_E8, WHITE) &&
                !is_square_attacked(e, SQ_F8, WHITE) &&
                !is_square_attacked(e, SQ_G8, WHITE)) {
                out[n++] = make_move(SQ_E8, SQ_G8, MF_CASTLE_K);
            }
            if ((e->castling & CR_BQ) &&
                (occ & (sq_bb(SQ_B8) | sq_bb(SQ_C8) | sq_bb(SQ_D8))) == 0 &&
                !is_square_attacked(e, SQ_E8, WHITE) &&
                !is_square_attacked(e, SQ_D8, WHITE) &&
                !is_square_attacked(e, SQ_C8, WHITE)) {
                out[n++] = make_move(SQ_E8, SQ_C8, MF_CASTLE_Q);
            }
        }
    }

    (void)opp;
    Bitboard knights = e->bb[us][PT_KNIGHT];
    while (knights) {
        int from = bb_pop_lsb(&knights);
        Bitboard att = KNIGHT_ATT[from] & empty;
        while (att) out[n++] = make_move(from, bb_pop_lsb(&att), MF_QUIET);
    }

    Bitboard bishops = e->bb[us][PT_BISHOP] | e->bb[us][PT_QUEEN];
    while (bishops) {
        int from = bb_pop_lsb(&bishops);
        Bitboard att = bishop_attacks(from, occ) & empty;
        while (att) out[n++] = make_move(from, bb_pop_lsb(&att), MF_QUIET);
    }

    Bitboard rooks = e->bb[us][PT_ROOK] | e->bb[us][PT_QUEEN];
    while (rooks) {
        int from = bb_pop_lsb(&rooks);
        Bitboard att = rook_attacks(from, occ) & empty;
        while (att) out[n++] = make_move(from, bb_pop_lsb(&att), MF_QUIET);
    }

    int ksq = e->king_sq[us];
    Bitboard katt = KING_ATT[ksq] & empty;
    while (katt) out[n++] = make_move(ksq, bb_pop_lsb(&katt), MF_QUIET);

    return n;
}

/* Generate all strictly legal moves (used at root, book matching, and user move validation) */
int gen_legal_moves(const Engine *e, Move *out) {
    Move pseudo[MAX_MOVES];
    int total = gen_captures(e, pseudo);
    total += gen_quiets(e, pseudo + total);

    uint8_t us  = e->stm;
    uint8_t opp = us ^ 1u;
    int ksq = e->king_sq[us];
    Bitboard checkers = attackers_to(e, ksq, e->occ_all) & e->occ[opp];
    Bitboard pinned   = pinned_pieces(e, us);

    int legal_n = 0;
    if (checkers == 0) {
        for (int i = 0; i < total; i++) {
            if (is_move_legal(e, pseudo[i], pinned)) {
                out[legal_n++] = pseudo[i];
            }
        }
    } else {
        /* When in check: king must move out of check, OR single checker must be captured/blocked */
        bool double_check = bb_more_than_one(checkers);
        int checker_sq = bb_lsb(checkers);
        Bitboard evade_mask = double_check ? 0 : (BETWEEN_BB[ksq][checker_sq] | checkers);

        for (int i = 0; i < total; i++) {
            Move mv = pseudo[i];
            int from = move_from(mv);
            int to   = move_to(mv);
            if (from == ksq) {
                if (is_move_legal(e, mv, pinned)) out[legal_n++] = mv;
            } else if (!double_check) {
                if (move_is_ep(mv)) {
                    int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
                    if ((cap_sq == checker_sq || (evade_mask & sq_bb(to))) &&
                        is_move_legal(e, mv, pinned)) {
                        out[legal_n++] = mv;
                    }
                } else if ((evade_mask & sq_bb(to)) && is_move_legal(e, mv, pinned)) {
                    out[legal_n++] = mv;
                }
            }
        }
    }
    return legal_n;
}
