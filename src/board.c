#include "knightstalker.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const int16_t SEE_PIECE_VAL[7] = { 100, 320, 330, 500, 950, 20000, 0 };

static const int8_t PHASE_INC[7] = { 0, 1, 1, 2, 4, 0, 0 };

static const uint8_t CASTLE_MASK[64] = {
    13, 15, 15, 15, 12, 15, 15, 14,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
     7, 15, 15, 15,  3, 15, 15, 11,
};

void board_clear(Engine *e) {
    bitboard_init();
    memset(e->bb, 0, sizeof(e->bb));
    e->occ[WHITE] = 0;
    e->occ[BLACK] = 0;
    e->occ_all    = 0;
    memset(e->board, NO_PIECE, sizeof(e->board));
    e->stm            = WHITE;
    e->king_sq[WHITE] = SQ_E1;
    e->king_sq[BLACK] = SQ_E8;
    e->castling       = 0;
    e->ep_sq          = SQ_NONE;
    e->hash            = 0;
    e->pawn_hash       = 0;
    e->nonpawn_hash[0] = 0;
    e->nonpawn_hash[1] = 0;
    e->halfmove_clock = 0;
    e->non_pawn_mat[WHITE] = 0;
    e->non_pawn_mat[BLACK] = 0;
    e->phase          = 0;
    e->game_ply       = 0;
    e->from_startpos  = false;
    e->book_enabled   = false;
}

static inline void put_piece(Engine *e, uint8_t pc, int sq) {
    uint8_t c  = pc_color(pc);
    uint8_t pt = pc_type(pc);
    Bitboard b = sq_bb(sq);
    e->bb[c][pt] |= b;
    e->occ[c]    |= b;
    e->occ_all   |= b;
    e->board[sq]  = pc;
}

void board_recompute_state(Engine *e) {
    uint64_t h = 0, ph = 0;
    uint64_t nph[2] = { 0, 0 };
    int phase = 0;
    int npm[2] = { 0, 0 };

    e->occ[WHITE] = 0;
    e->occ[BLACK] = 0;
    for (int sq = 0; sq < 64; sq++) {
        uint8_t pc = e->board[sq];
        if (pc == NO_PIECE) continue;
        uint8_t c  = pc_color(pc);
        uint8_t pt = pc_type(pc);
        e->occ[c] |= sq_bb(sq);
        uint64_t k = ZOBRIST_PC[pc][sq];
        h ^= k;
        if (pt == PT_PAWN) {
            ph ^= k;
        } else {
            nph[c] ^= k;
            if (pt == PT_KING) {
                e->king_sq[c] = (uint8_t)sq;
            } else {
                npm[c] += SEE_PIECE_VAL[pt];
                phase  += PHASE_INC[pt];
            }
        }
    }
    e->occ_all = e->occ[WHITE] | e->occ[BLACK];
    h ^= ZOBRIST_CASTLE[e->castling & 0x0Fu];
    if (e->ep_sq < 64u) h ^= ZOBRIST_EP[sq_file(e->ep_sq)];
    if (e->stm == BLACK) h ^= ZOBRIST_STM;

    e->hash            = h;
    e->pawn_hash       = ph;
    e->nonpawn_hash[0] = nph[0];
    e->nonpawn_hash[1] = nph[1];
    e->phase           = phase;
    e->non_pawn_mat[0] = npm[0];
    e->non_pawn_mat[1] = npm[1];
}

void board_init_startpos(Engine *e) {
    board_set_fen(e, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    e->from_startpos = true;
    e->book_enabled  = e->opt_own_book;
}

bool board_set_fen(Engine *e, const char *fen) {
    if (!fen) return false;
    board_clear(e);

    const char *p = fen;
    while (*p && isspace((unsigned char)*p)) p++;

    int rank = 7, file = 0;
    int wk_cnt = 0, bk_cnt = 0;

    while (*p && *p != ' ') {
        char c = *p++;
        if (c == '/') {
            if (file != 8 || rank == 0) return false;
            rank--;
            file = 0;
            continue;
        }
        if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return false;
            continue;
        }
        if (file >= 8) return false;

        uint8_t pc = NO_PIECE;
        switch (c) {
        case 'P': pc = WP; break;
        case 'N': pc = WN; break;
        case 'B': pc = WB; break;
        case 'R': pc = WR; break;
        case 'Q': pc = WQ; break;
        case 'K': pc = WK; wk_cnt++; break;
        case 'p': pc = BP; break;
        case 'n': pc = BN; break;
        case 'b': pc = BB; break;
        case 'r': pc = BR; break;
        case 'q': pc = BQ; break;
        case 'k': pc = BK; bk_cnt++; break;
        default: return false;
        }
        put_piece(e, pc, sq_make(rank, file));
        file++;
    }

    if (rank != 0 || file != 8 || wk_cnt != 1 || bk_cnt != 1) return false;

    /* Side to move */
    while (*p == ' ') p++;
    if (*p == 'w')      e->stm = WHITE;
    else if (*p == 'b') e->stm = BLACK;
    else return false;
    while (*p && *p != ' ') p++;

    /* Castling rights (validated against actual king/rook squares!) */
    while (*p == ' ') p++;
    uint8_t cr = 0;
    while (*p && *p != ' ') {
        if (*p == 'K' && e->board[SQ_E1] == WK && e->board[SQ_H1] == WR) cr |= CR_WK;
        else if (*p == 'Q' && e->board[SQ_E1] == WK && e->board[SQ_A1] == WR) cr |= CR_WQ;
        else if (*p == 'k' && e->board[SQ_E8] == BK && e->board[SQ_H8] == BR) cr |= CR_BK;
        else if (*p == 'q' && e->board[SQ_E8] == BK && e->board[SQ_A8] == BR) cr |= CR_BQ;
        p++;
    }
    e->castling = cr;

    /* En passant target square (validated against enemy pawn presence!) */
    while (*p == ' ') p++;
    if (*p >= 'a' && *p <= 'h' && (p[1] == '3' || p[1] == '6')) {
        int ef = p[0] - 'a';
        int er = p[1] - '1';
        int ep_target = sq_make(er, ef);
        if (e->stm == WHITE && er == 5 && e->board[sq_make(4, ef)] == BP && e->board[ep_target] == NO_PIECE) {
            e->ep_sq = (uint8_t)ep_target;
        } else if (e->stm == BLACK && er == 2 && e->board[sq_make(3, ef)] == WP && e->board[ep_target] == NO_PIECE) {
            e->ep_sq = (uint8_t)ep_target;
        }
    }
    while (*p && *p != ' ') p++;

    /* Halfmove clock */
    while (*p == ' ') p++;
    if (*p >= '0' && *p <= '9') {
        int hm = atoi(p);
        if (hm >= 0 && hm < 200) e->halfmove_clock = hm;
    }

    board_recompute_state(e);

    /* Reject illegal FEN where side NOT to move is already in check */
    if (is_square_attacked(e, e->king_sq[e->stm ^ 1u], e->stm)) return false;

    e->from_startpos = false;
    e->book_enabled  = false;
    return true;
}

/* ---- Attackers, Pins, Legality & Check Detection ---- */

Bitboard attackers_to(const Engine *e, int sq, Bitboard occ) {
    Bitboard rooks_queens   = e->bb[WHITE][PT_ROOK]   | e->bb[BLACK][PT_ROOK]
                            | e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN];
    Bitboard bishops_queens = e->bb[WHITE][PT_BISHOP] | e->bb[BLACK][PT_BISHOP]
                            | e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN];

    return (PAWN_ATT[BLACK][sq] & e->bb[WHITE][PT_PAWN])
         | (PAWN_ATT[WHITE][sq] & e->bb[BLACK][PT_PAWN])
         | (KNIGHT_ATT[sq] & (e->bb[WHITE][PT_KNIGHT] | e->bb[BLACK][PT_KNIGHT]))
         | (KING_ATT[sq]   & (e->bb[WHITE][PT_KING]   | e->bb[BLACK][PT_KING]))
         | (rook_attacks(sq, occ)   & rooks_queens)
         | (bishop_attacks(sq, occ) & bishops_queens);
}

static inline bool is_square_attacked_occ(const Engine *e, int sq, uint8_t att_c, Bitboard occ) {
    if (PAWN_ATT[att_c ^ 1u][sq] & e->bb[att_c][PT_PAWN]) return true;
    if (KNIGHT_ATT[sq] & e->bb[att_c][PT_KNIGHT])         return true;
    if (KING_ATT[sq]   & e->bb[att_c][PT_KING])           return true;
    if (rook_attacks(sq, occ)   & (e->bb[att_c][PT_ROOK]   | e->bb[att_c][PT_QUEEN])) return true;
    if (bishop_attacks(sq, occ) & (e->bb[att_c][PT_BISHOP] | e->bb[att_c][PT_QUEEN])) return true;
    return false;
}

bool is_square_attacked(const Engine *e, int sq, uint8_t attacker_color) {
    return is_square_attacked_occ(e, sq, attacker_color, e->occ_all);
}

Bitboard pinned_pieces(const Engine *e, uint8_t color) {
    uint8_t opp = color ^ 1u;
    int ksq = e->king_sq[color];
    Bitboard pinned = 0;

    Bitboard snipers = (rook_attacks(ksq, 0)   & (e->bb[opp][PT_ROOK]   | e->bb[opp][PT_QUEEN]))
                     | (bishop_attacks(ksq, 0) & (e->bb[opp][PT_BISHOP] | e->bb[opp][PT_QUEEN]));
    while (snipers) {
        int s = bb_pop_lsb(&snipers);
        Bitboard between = BETWEEN_BB[ksq][s] & e->occ_all;
        if (between && !bb_more_than_one(between)) {
            pinned |= (between & e->occ[color]);
        }
    }
    return pinned;
}

/* O(1) legality check for pseudo-legal moves (handles king retreats, pins, castling & EP pins!) */
bool is_move_legal(const Engine *e, Move mv, Bitboard pinned) {
    uint8_t us  = e->stm;
    uint8_t opp = us ^ 1u;
    int from = move_from(mv);
    int to   = move_to(mv);
    int ksq  = e->king_sq[us];

    if (KS_UNLIKELY(move_is_ep(mv))) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        Bitboard occ = (e->occ_all ^ sq_bb(from) ^ sq_bb(cap_sq)) | sq_bb(to);
        return !(rook_attacks(ksq, occ)   & (e->bb[opp][PT_ROOK]   | e->bb[opp][PT_QUEEN]))
            && !(bishop_attacks(ksq, occ) & (e->bb[opp][PT_BISHOP] | e->bb[opp][PT_QUEEN]));
    }

    if (from == ksq) {
        if (move_is_castle(mv)) return true; /* Castling path & king safety already verified in movegen */
        return !is_square_attacked_occ(e, to, opp, e->occ_all ^ sq_bb(ksq));
    }

    return (pinned & sq_bb(from)) == 0 || (LINE_BB[ksq][from] & sq_bb(to)) != 0;
}

bool gives_check(const Engine *e, Move mv) {
    uint8_t us   = e->stm;
    uint8_t opp  = us ^ 1u;
    int from     = move_from(mv);
    int to       = move_to(mv);
    int opp_ksq  = e->king_sq[opp];
    uint8_t pc   = e->board[from];
    uint8_t pt   = move_is_promo(mv) ? move_promo_pt(mv) : pc_type(pc);
    Bitboard occ = (e->occ_all ^ sq_bb(from)) | sq_bb(to);

    /* 1. Direct check from 'to' (zero magic lookups via LINE_BB / BETWEEN_BB) */
    switch (pt) {
    case PT_PAWN:
        if (PAWN_ATT[us][to] & sq_bb(opp_ksq)) return true;
        break;
    case PT_KNIGHT:
        if (KNIGHT_ATT[to] & sq_bb(opp_ksq)) return true;
        break;
    case PT_BISHOP:
        if (LINE_BB[opp_ksq][to] && (to >> 3) != (opp_ksq >> 3) && (to & 7) != (opp_ksq & 7) &&
            (BETWEEN_BB[opp_ksq][to] & occ) == 0) return true;
        break;
    case PT_ROOK:
        if (((to >> 3) == (opp_ksq >> 3) || (to & 7) == (opp_ksq & 7)) &&
            to != opp_ksq && (BETWEEN_BB[opp_ksq][to] & occ) == 0) return true;
        break;
    case PT_QUEEN:
        if (LINE_BB[opp_ksq][to] && (BETWEEN_BB[opp_ksq][to] & occ) == 0) return true;
        break;
    default:
        break;
    }

    /* 2. Special moves: castling rook check & EP victim-square discovered check */
    if (KS_UNLIKELY(move_is_castle(mv))) {
        int r_from = (move_flags(mv) == MF_CASTLE_K) ? (to + 1) : (to - 2);
        int r_to   = (move_flags(mv) == MF_CASTLE_K) ? (to - 1) : (to + 1);
        Bitboard cocc = (occ ^ sq_bb(r_from)) | sq_bb(r_to);
        return (rook_attacks(r_to, cocc) & sq_bb(opp_ksq)) != 0;
    }

    if (KS_UNLIKELY(move_is_ep(mv))) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        occ ^= sq_bb(cap_sq);
        return ((rook_attacks(opp_ksq, occ)   & (e->bb[us][PT_ROOK]   | e->bb[us][PT_QUEEN])) != 0)
            || ((bishop_attacks(opp_ksq, occ) & (e->bb[us][PT_BISHOP] | e->bb[us][PT_QUEEN])) != 0);
    }

    /* 3. Discovered check through 'from' (single-axis magic lookup only) */
    if (LINE_BB[opp_ksq][from] && !(LINE_BB[opp_ksq][from] & sq_bb(to))) {
        if ((from >> 3) == (opp_ksq >> 3) || (from & 7) == (opp_ksq & 7)) {
            if (rook_attacks(opp_ksq, occ) & (e->bb[us][PT_ROOK] | e->bb[us][PT_QUEEN])) return true;
        } else {
            if (bishop_attacks(opp_ksq, occ) & (e->bb[us][PT_BISHOP] | e->bb[us][PT_QUEEN])) return true;
        }
    }
    return false;
}

/* ---- Exact Bitboard X-Ray Static Exchange Evaluation (SEE) ---- */

int see_exact(const Engine *e, Move mv) {
    if (move_is_castle(mv)) return 0;

    int from = move_from(mv);
    int to   = move_to(mv);
    uint8_t us  = e->stm;
    uint8_t pc  = e->board[from];
    uint8_t pt  = pc_type(pc);

    int gain[32];
    int d = 0;

    int next_val = SEE_PIECE_VAL[pt];
    int init_cap = 0;
    if (move_is_ep(mv)) {
        init_cap = SEE_PIECE_VAL[PT_PAWN];
    } else if (e->board[to] != NO_PIECE) {
        init_cap = SEE_PIECE_VAL[pc_type(e->board[to])];
    }
    if (move_is_promo(mv)) {
        uint8_t ppt = move_promo_pt(mv);
        init_cap += SEE_PIECE_VAL[ppt] - SEE_PIECE_VAL[PT_PAWN];
        next_val  = SEE_PIECE_VAL[ppt];
    }
    gain[0] = init_cap;

    Bitboard occ = e->occ_all ^ sq_bb(from);
    if (move_is_ep(mv)) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        occ ^= sq_bb(cap_sq);
    }

    Bitboard diag_sliders  = e->bb[WHITE][PT_BISHOP] | e->bb[BLACK][PT_BISHOP]
                           | e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN];
    Bitboard ortho_sliders = e->bb[WHITE][PT_ROOK]   | e->bb[BLACK][PT_ROOK]
                           | e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN];

    Bitboard att = attackers_to(e, to, occ) & occ;
    uint8_t side = us ^ 1u;

    while (d < 31) {
        Bitboard stm_att = att & e->occ[side];
        if (!stm_att) break;

        /* Pick least valuable attacker for 'side' */
        int lva_pt = PT_NONE;
        Bitboard subset = 0;
        for (int p = PT_PAWN; p <= PT_KING; p++) {
            subset = stm_att & e->bb[side][p];
            if (subset) {
                lva_pt = p;
                break;
            }
        }
        if (lva_pt == PT_NONE) break;

        d++;
        gain[d] = next_val - gain[d - 1];
        if (gain[d] < 0 && -gain[d - 1] < 0) {
            /* Even if we stop or continue, pruning bound doesn't hurt exact minimax below */
        }
        next_val = SEE_PIECE_VAL[lva_pt];

        /* Remove used attacker & discover x-ray sliders behind it */
        Bitboard lva_bb = subset & (0ULL - subset);
        occ ^= lva_bb;
        if (lva_pt == PT_PAWN || lva_pt == PT_BISHOP || lva_pt == PT_QUEEN) {
            att |= bishop_attacks(to, occ) & diag_sliders;
        }
        if (lva_pt == PT_ROOK || lva_pt == PT_QUEEN) {
            att |= rook_attacks(to, occ) & ortho_sliders;
        }
        att &= occ;
        side ^= 1u;
    }

    while (--d >= 0) {
        int neg = -gain[d + 1];
        if (neg < gain[d]) gain[d] = neg;
    }
    return gain[0];
}

/* Fast early-exit threshold SEE (mathematically equivalent to see_exact(e, mv) >= threshold) */
bool see_ge(const Engine *e, Move mv, int threshold) {
    if (move_is_castle(mv)) return 0 >= threshold;

    int from = move_from(mv);
    int to   = move_to(mv);
    uint8_t us = e->stm;
    uint8_t pt = pc_type(e->board[from]);

    int next_val = SEE_PIECE_VAL[pt];
    int init_cap = 0;
    if (KS_UNLIKELY(move_is_ep(mv))) {
        init_cap = SEE_PIECE_VAL[PT_PAWN];
    } else if (e->board[to] != NO_PIECE) {
        init_cap = SEE_PIECE_VAL[pc_type(e->board[to])];
    }
    if (KS_UNLIKELY(move_is_promo(mv))) {
        uint8_t ppt = move_promo_pt(mv);
        init_cap += SEE_PIECE_VAL[ppt] - SEE_PIECE_VAL[PT_PAWN];
        next_val  = SEE_PIECE_VAL[ppt];
    }

    int swap = init_cap - threshold;
    if (swap < 0) return false;

    swap = next_val - swap;
    if (swap <= 0) return true;

    Bitboard occ = e->occ_all ^ sq_bb(from);
    if (KS_UNLIKELY(move_is_ep(mv))) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        occ ^= sq_bb(cap_sq);
    }

    Bitboard diag_sliders  = e->bb[WHITE][PT_BISHOP] | e->bb[BLACK][PT_BISHOP]
                           | e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN];
    Bitboard ortho_sliders = e->bb[WHITE][PT_ROOK]   | e->bb[BLACK][PT_ROOK]
                           | e->bb[WHITE][PT_QUEEN]  | e->bb[BLACK][PT_QUEEN];

    Bitboard att = attackers_to(e, to, occ) & occ;
    uint8_t side = us ^ 1u;
    int res = 1;

    for (;;) {
        Bitboard stm_att = att & e->occ[side];
        if (!stm_att) break;

        res ^= 1;

        int lva_pt;
        Bitboard subset;
        if ((subset = stm_att & e->bb[side][PT_PAWN]) != 0)        lva_pt = PT_PAWN;
        else if ((subset = stm_att & e->bb[side][PT_KNIGHT]) != 0) lva_pt = PT_KNIGHT;
        else if ((subset = stm_att & e->bb[side][PT_BISHOP]) != 0) lva_pt = PT_BISHOP;
        else if ((subset = stm_att & e->bb[side][PT_ROOK]) != 0)   lva_pt = PT_ROOK;
        else if ((subset = stm_att & e->bb[side][PT_QUEEN]) != 0)  lva_pt = PT_QUEEN;
        else {
            return (att & ~e->occ[side]) ? (res ^ 1) != 0 : res != 0;
        }

        if ((swap = SEE_PIECE_VAL[lva_pt] - swap) < res) break;

        Bitboard lva_bb = subset & (0ULL - subset);
        occ ^= lva_bb;
        if (lva_pt == PT_PAWN || lva_pt == PT_BISHOP || lva_pt == PT_QUEEN) {
            att |= bishop_attacks(to, occ) & diag_sliders;
        }
        if (lva_pt == PT_ROOK || lva_pt == PT_QUEEN) {
            att |= rook_attacks(to, occ) & ortho_sliders;
        }
        att &= occ;
        side ^= 1u;
    }

    return res != 0;
}

/* ---- Pure Bitboard Make / Unmake ---- */

void do_move(Engine *e, int ply, Move mv) {
    int p = PLY_BASE + ply;
    int from = move_from(mv);
    int to   = move_to(mv);
    uint8_t flags = move_flags(mv);
    uint8_t us  = e->stm;
    uint8_t opp = us ^ 1u;

    e->nodes++;

    PlyState *st = &e->stack[p];
    st->hash            = e->hash;
    st->pawn_hash       = e->pawn_hash;
    st->nonpawn_hash[0] = e->nonpawn_hash[0];
    st->nonpawn_hash[1] = e->nonpawn_hash[1];
    st->halfmove        = e->halfmove_clock;
    st->castling        = e->castling;
    st->ep_sq           = e->ep_sq;
    st->cur_move        = mv;

    uint64_t h  = e->hash;
    uint64_t ph = e->pawn_hash;
    uint64_t nph0 = e->nonpawn_hash[0];
    uint64_t nph1 = e->nonpawn_hash[1];

    if (e->ep_sq < 64u) {
        h ^= ZOBRIST_EP[sq_file(e->ep_sq)];
        e->ep_sq = SQ_NONE;
    }

    uint8_t pc  = e->board[from];
    uint8_t pt  = pc_type(pc);
    uint8_t cap = e->board[to];
    st->moved_pc    = pc;
    st->captured_pc = cap;

    Bitboard from_bb = sq_bb(from);
    Bitboard to_bb   = sq_bb(to);

    /* Remove moved piece from 'from' */
    e->bb[us][pt] ^= from_bb;
    e->occ[us]    ^= from_bb;
    e->board[from] = NO_PIECE;
    uint64_t kf = ZOBRIST_PC[pc][from];
    h ^= kf;
    if (pt == PT_PAWN) ph ^= kf;
    else if (us == WHITE) nph0 ^= kf;
    else                  nph1 ^= kf;

    /* Handle capture on 'to' */
    if (cap != NO_PIECE) {
        uint8_t cpt = pc_type(cap);
        e->bb[opp][cpt] ^= to_bb;
        e->occ[opp]     ^= to_bb;
        uint64_t kc = ZOBRIST_PC[cap][to];
        h ^= kc;
        if (cpt == PT_PAWN) {
            ph ^= kc;
        } else {
            if (opp == WHITE) nph0 ^= kc;
            else              nph1 ^= kc;
            e->non_pawn_mat[opp] -= SEE_PIECE_VAL[cpt];
            e->phase             -= PHASE_INC[cpt];
        }
        e->halfmove_clock = 0;
    } else if (pt == PT_PAWN) {
        e->halfmove_clock = 0;
    } else {
        e->halfmove_clock++;
    }

    /* Place moved (or promoted) piece on 'to' */
    uint8_t final_pt = pt;
    uint8_t final_pc = pc;
    if (KS_UNLIKELY(move_is_promo(mv))) {
        final_pt = move_promo_pt(mv);
        final_pc = make_piece(us, final_pt);
        e->non_pawn_mat[us] += SEE_PIECE_VAL[final_pt];
        e->phase            += PHASE_INC[final_pt];
    }

    e->bb[us][final_pt] |= to_bb;
    e->occ[us]          |= to_bb;
    e->board[to]         = final_pc;
    uint64_t kt = ZOBRIST_PC[final_pc][to];
    h ^= kt;
    if (final_pt == PT_PAWN) ph ^= kt;
    else if (us == WHITE) nph0 ^= kt;
    else                  nph1 ^= kt;

    if (pt == PT_KING) {
        e->king_sq[us] = (uint8_t)to;
        if (KS_UNLIKELY(flags == MF_CASTLE_K || flags == MF_CASTLE_Q)) {
            int r_from = (flags == MF_CASTLE_K) ? (to + 1) : (to - 2);
            int r_to   = (flags == MF_CASTLE_K) ? (to - 1) : (to + 1);
            uint8_t rook_pc = make_piece(us, PT_ROOK);
            Bitboard r_mask = sq_bb(r_from) | sq_bb(r_to);
            e->bb[us][PT_ROOK] ^= r_mask;
            e->occ[us]         ^= r_mask;
            e->board[r_from]    = NO_PIECE;
            e->board[r_to]      = rook_pc;
            uint64_t kr = ZOBRIST_PC[rook_pc][r_from] ^ ZOBRIST_PC[rook_pc][r_to];
            h ^= kr;
            if (us == WHITE) nph0 ^= kr;
            else             nph1 ^= kr;
        }
    } else if (flags == MF_DOUBLE_PUSH) {
        e->ep_sq = (uint8_t)((from + to) >> 1);
        h ^= ZOBRIST_EP[sq_file(e->ep_sq)];
    } else if (KS_UNLIKELY(flags == MF_EP)) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        uint8_t ep_pc = make_piece(opp, PT_PAWN);
        Bitboard ep_bb = sq_bb(cap_sq);
        e->bb[opp][PT_PAWN] ^= ep_bb;
        e->occ[opp]         ^= ep_bb;
        e->board[cap_sq]     = NO_PIECE;
        uint64_t ke = ZOBRIST_PC[ep_pc][cap_sq];
        h  ^= ke;
        ph ^= ke;
    }

    /* Update castling rights incrementally */
    uint8_t new_cr = e->castling & CASTLE_MASK[from] & CASTLE_MASK[to];
    if (new_cr != e->castling) {
        h ^= ZOBRIST_CASTLE[e->castling] ^ ZOBRIST_CASTLE[new_cr];
        e->castling = new_cr;
    }

    e->occ_all         = e->occ[WHITE] | e->occ[BLACK];
    e->hash            = h ^ ZOBRIST_STM;
    e->pawn_hash       = ph;
    e->nonpawn_hash[0] = nph0;
    e->nonpawn_hash[1] = nph1;
    e->stm             = opp;
}

void undo_move(Engine *e, int ply, Move mv) {
    int p = PLY_BASE + ply;
    int from = move_from(mv);
    int to   = move_to(mv);
    uint8_t flags = move_flags(mv);

    e->stm ^= 1u;
    uint8_t us  = e->stm;
    uint8_t opp = us ^ 1u;
    const PlyState *st = &e->stack[p];

    uint8_t orig_pc  = st->moved_pc;
    uint8_t orig_pt  = pc_type(orig_pc);
    uint8_t final_pt = move_is_promo(mv) ? move_promo_pt(mv) : orig_pt;

    Bitboard from_bb = sq_bb(from);
    Bitboard to_bb   = sq_bb(to);

    /* Remove piece from 'to' and restore original piece on 'from' */
    e->bb[us][final_pt] ^= to_bb;
    e->occ[us]          ^= to_bb;
    e->bb[us][orig_pt]  |= from_bb;
    e->occ[us]          |= from_bb;
    e->board[from]       = orig_pc;

    if (KS_UNLIKELY(move_is_promo(mv))) {
        e->non_pawn_mat[us] -= SEE_PIECE_VAL[final_pt];
        e->phase            -= PHASE_INC[final_pt];
    }

    /* Restore captured piece on 'to' (if any) */
    uint8_t cap = st->captured_pc;
    e->board[to] = cap;
    if (cap != NO_PIECE) {
        uint8_t cpt = pc_type(cap);
        e->bb[opp][cpt] |= to_bb;
        e->occ[opp]     |= to_bb;
        if (cpt != PT_PAWN) {
            e->non_pawn_mat[opp] += SEE_PIECE_VAL[cpt];
            e->phase             += PHASE_INC[cpt];
        }
    }

    if (orig_pt == PT_KING) {
        e->king_sq[us] = (uint8_t)from;
        if (KS_UNLIKELY(flags == MF_CASTLE_K || flags == MF_CASTLE_Q)) {
            int r_from = (flags == MF_CASTLE_K) ? (to + 1) : (to - 2);
            int r_to   = (flags == MF_CASTLE_K) ? (to - 1) : (to + 1);
            uint8_t rook_pc = make_piece(us, PT_ROOK);
            Bitboard r_mask = sq_bb(r_from) | sq_bb(r_to);
            e->bb[us][PT_ROOK] ^= r_mask;
            e->occ[us]         ^= r_mask;
            e->board[r_to]      = NO_PIECE;
            e->board[r_from]    = rook_pc;
        }
    } else if (KS_UNLIKELY(flags == MF_EP)) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        Bitboard ep_bb = sq_bb(cap_sq);
        e->bb[opp][PT_PAWN] |= ep_bb;
        e->occ[opp]         |= ep_bb;
        e->board[cap_sq]     = make_piece(opp, PT_PAWN);
    }

    e->occ_all         = e->occ[WHITE] | e->occ[BLACK];
    e->hash            = st->hash;
    e->pawn_hash       = st->pawn_hash;
    e->nonpawn_hash[0] = st->nonpawn_hash[0];
    e->nonpawn_hash[1] = st->nonpawn_hash[1];
    e->halfmove_clock  = st->halfmove;
    e->castling        = st->castling;
    e->ep_sq           = st->ep_sq;
}

void do_null_move(Engine *e, int ply) {
    int p = PLY_BASE + ply;
    PlyState *st = &e->stack[p];
    st->hash            = e->hash;
    st->pawn_hash       = e->pawn_hash;
    st->nonpawn_hash[0] = e->nonpawn_hash[0];
    st->nonpawn_hash[1] = e->nonpawn_hash[1];
    st->halfmove        = e->halfmove_clock;
    st->castling    = e->castling;
    st->ep_sq       = e->ep_sq;
    st->cur_move    = MOVE_NONE;
    st->moved_pc    = NO_PIECE;
    st->captured_pc = NO_PIECE;

    uint64_t h = e->hash;
    if (e->ep_sq < 64u) {
        h ^= ZOBRIST_EP[sq_file(e->ep_sq)];
        e->ep_sq = SQ_NONE;
    }
    e->hash = h ^ ZOBRIST_STM;
    e->stm ^= 1u;
    e->halfmove_clock++;
}

void undo_null_move(Engine *e, int ply) {
    int p = PLY_BASE + ply;
    const PlyState *st = &e->stack[p];
    e->stm ^= 1u;
    e->hash            = st->hash;
    e->pawn_hash       = st->pawn_hash;
    e->nonpawn_hash[0] = st->nonpawn_hash[0];
    e->nonpawn_hash[1] = st->nonpawn_hash[1];
    e->halfmove_clock  = st->halfmove;
    e->castling       = st->castling;
    e->ep_sq          = st->ep_sq;
}

bool play_user_move(Engine *e, Move mv) {
    Move legal[MAX_MOVES];
    int n = gen_legal_moves(e, legal);
    Move matched = MOVE_NONE;
    for (int i = 0; i < n; i++) {
        if (legal[i] == mv) {
            matched = legal[i];
            break;
        }
    }
    if (matched == MOVE_NONE) return false;

    if (e->game_ply >= MAX_GAME_HIST) {
        /* Safe ring-shift keeping recent 128 plies for repetition tracking */
        int shift = MAX_GAME_HIST - 128;
        memmove(&e->game_hist[0], &e->game_hist[shift], 128 * sizeof(GameHistEntry));
        e->game_ply = 128;
        e->book_enabled = false;
    }

    GameHistEntry *gh = &e->game_hist[e->game_ply++];
    gh->mv          = matched;
    gh->hash        = e->hash;
    gh->halfmove    = e->halfmove_clock;
    gh->castling    = e->castling;
    gh->ep_sq       = e->ep_sq;
    gh->captured_pc = e->board[move_to(matched)];

    do_move(e, 0, matched);
    e->nodes = 0;
    return true;
}

/* ---- O(1) Zobrist Repetition & Insufficient Material Draws ---- */

bool is_repetition(const Engine *e, int ply) {
    if (e->halfmove_clock < 4) return false;
    uint64_t cur = e->hash;
    int dist_lim = e->halfmove_clock;

    /* 1. Search stack (any 2-fold repetition in search tree is a draw) */
    int p = PLY_BASE + ply;
    for (int step = 2; step <= dist_lim && step <= ply; step += 2) {
        if (e->stack[p - step].cur_move == MOVE_NONE) break; /* Don't cross null move */
        if (e->stack[p - step].hash == cur) return true;
    }

    /* 2. Prior game history (if already seen before root, 1 match in search = 2-fold rep) */
    int start_g = e->game_ply - 1;
    int max_back = dist_lim - ply;
    if (max_back > 0) {
        for (int back = (ply & 1) ? 1 : 2; back <= max_back; back += 2) {
            int gi = start_g - (back - 1);
            if (gi < 0) break;
            if (e->game_hist[gi].hash == cur) return true;
        }
    }
    return false;
}

bool is_insufficient_material(const Engine *e) {
    /* Any pawn, rook, or queen can force mate */
    if ((e->bb[WHITE][PT_PAWN] | e->bb[BLACK][PT_PAWN] |
         e->bb[WHITE][PT_ROOK] | e->bb[BLACK][PT_ROOK] |
         e->bb[WHITE][PT_QUEEN]| e->bb[BLACK][PT_QUEEN]) != 0) {
        return false;
    }

    int wn = bb_popcount(e->bb[WHITE][PT_KNIGHT]);
    int wb = bb_popcount(e->bb[WHITE][PT_BISHOP]);
    int bn = bb_popcount(e->bb[BLACK][PT_KNIGHT]);
    int bb = bb_popcount(e->bb[BLACK][PT_BISHOP]);
    int total_minors = wn + wb + bn + bb;

    /* K vs K, K+N vs K, K+B vs K */
    if (total_minors <= 1) return true;

    /* K+B vs K+B on same-colored squares */
    if (total_minors == 2 && wb == 1 && bb == 1) {
        int wsq = bb_lsb(e->bb[WHITE][PT_BISHOP]);
        int bsq = bb_lsb(e->bb[BLACK][PT_BISHOP]);
        int wc = ((wsq >> 3) + (wsq & 7)) & 1;
        int bc = ((bsq >> 3) + (bsq & 7)) & 1;
        if (wc == bc) return true;
    }
    return false;
}

void board_to_fen(const Engine *e, char *buf, size_t cap) {
    static const char PC_CHARS[16] = {
        '.', 'P', 'N', 'B', 'R', 'Q', 'K', '.',
        '.', 'p', 'n', 'b', 'r', 'q', 'k', '.'
    };
    if (!buf || cap < 16) return;
    size_t pos = 0;

    for (int r = 7; r >= 0 && pos + 4 < cap; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            uint8_t pc = e->board[(r << 3) | f];
            if (pc == NO_PIECE) {
                empty++;
            } else {
                if (empty > 0) {
                    buf[pos++] = (char)('0' + empty);
                    empty = 0;
                }
                buf[pos++] = PC_CHARS[pc & 15u];
            }
        }
        if (empty > 0) buf[pos++] = (char)('0' + empty);
        if (r > 0) buf[pos++] = '/';
    }

    char cast[5];
    int ci = 0;
    if (e->castling & CR_WK) cast[ci++] = 'K';
    if (e->castling & CR_WQ) cast[ci++] = 'Q';
    if (e->castling & CR_BK) cast[ci++] = 'k';
    if (e->castling & CR_BQ) cast[ci++] = 'q';
    if (ci == 0) cast[ci++] = '-';
    cast[ci] = '\0';

    char ep[4];
    if (e->ep_sq < 64u) {
        ep[0] = (char)('a' + sq_file(e->ep_sq));
        ep[1] = (char)('1' + sq_rank(e->ep_sq));
        ep[2] = '\0';
    } else {
        ep[0] = '-';
        ep[1] = '\0';
    }

    int fullmove = 1 + (e->game_ply / 2);
    snprintf(buf + pos, cap - pos, " %c %s %s %d %d",
             (e->stm == WHITE) ? 'w' : 'b', cast, ep, e->halfmove_clock, fullmove);
}
