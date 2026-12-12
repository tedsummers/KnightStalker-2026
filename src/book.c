#include "knightstalker.h"
#include "tables.h"

/*
 * Native C23 implementation of FRITZ.FBK opening book tree lookup (Pure 64-Square Bitboard)
 *
 * Binary format of FRITZ.FBK (2 bytes per node, DFS pre-order, native 0..63 squares!):
 *   byte0 bits 0..5 : from square (0..63, a1=0..h8=63)
 *   byte0 bit  6    : 1 = last sibling at this ply (0 = has next sibling)
 *   byte0 bit  7    : 1 = leaf node (no children)
 *   byte1 bits 0..5 : to square (0..63)
 *   byte1 bit  7    : 1 = avoid selecting (still traversed for opponent lines)
 *
 * Includes all audited fixes:
 *   - Only probes when position originated from startpos (from_startpos == true)
 *   - Same-side parity transposition matching + per-branch used_mask deduplication
 *   - Strict legality matching against gen_legal_moves() (preserving exact flags!)
 *   - Optional GambitMode: steers into classic White & Black gambit lines stored in FRITZ.FBK
 */

typedef struct {
    uint8_t side;
    uint8_t len;
    uint8_t from[10];
    uint8_t to[10];
} GambitLine;

/* Curated classic White & Black gambit lines (matched in GambitMode) */
static const GambitLine GAMBIT_LINES[] = {
    /* White Gambits (9) */
    { WHITE, 3, { SQ_E2, SQ_E7, SQ_F2 }, { SQ_E4, SQ_E5, SQ_F4 } },                                      /* King's Gambit */
    { WHITE, 3, { SQ_E2, SQ_E7, SQ_D2 }, { SQ_E4, SQ_E5, SQ_D4 } },                                      /* Center / Danish Gambit */
    { WHITE, 5, { SQ_E2, SQ_E7, SQ_B1, SQ_G8, SQ_F2 }, { SQ_E4, SQ_E5, SQ_C3, SQ_F6, SQ_F4 } },         /* Vienna Gambit */
    { WHITE, 7, { SQ_E2, SQ_E7, SQ_G1, SQ_B8, SQ_F1, SQ_F8, SQ_B2 }, { SQ_E4, SQ_E5, SQ_F3, SQ_C6, SQ_C4, SQ_C5, SQ_B4 } }, /* Evans Gambit */
    { WHITE, 9, { SQ_E2, SQ_E7, SQ_G1, SQ_G8, SQ_F3, SQ_D7, SQ_E5, SQ_E8, SQ_D2 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_F6, SQ_E5, SQ_D6, SQ_F7, SQ_F7, SQ_D4 } },                     /* Cochrane Gambit */
    { WHITE, 5, { SQ_E2, SQ_C7, SQ_D2, SQ_C5, SQ_C2 }, { SQ_E4, SQ_C5, SQ_D4, SQ_D4, SQ_C3 } },         /* Smith-Morra Gambit */
    { WHITE, 3, { SQ_E2, SQ_C7, SQ_B2 }, { SQ_E4, SQ_C5, SQ_B4 } },                                      /* Sicilian Wing Gambit */
    { WHITE, 3, { SQ_D2, SQ_D7, SQ_C2 }, { SQ_D4, SQ_D5, SQ_C4 } },                                      /* Queen's Gambit */
    { WHITE, 3, { SQ_D2, SQ_D7, SQ_E2 }, { SQ_D4, SQ_D5, SQ_E4 } },                                      /* Blackmar-Diemer Gambit */

    /* Black Gambits (7) */
    { BLACK, 4, { SQ_D2, SQ_G8, SQ_C2, SQ_E7 }, { SQ_D4, SQ_F6, SQ_C4, SQ_E5 } },                        /* Budapest Gambit */
    { BLACK, 6, { SQ_D2, SQ_G8, SQ_C2, SQ_C7, SQ_D4, SQ_B7 }, { SQ_D4, SQ_F6, SQ_C4, SQ_C5, SQ_D5, SQ_B5 } }, /* Benko Gambit */
    { BLACK, 4, { SQ_D2, SQ_D7, SQ_C2, SQ_E7 }, { SQ_D4, SQ_D5, SQ_C4, SQ_E5 } },                        /* Albin Countergambit */
    { BLACK, 4, { SQ_E2, SQ_E7, SQ_G1, SQ_F7 }, { SQ_E4, SQ_E5, SQ_F3, SQ_F5 } },                        /* Latvian Gambit */
    { BLACK, 4, { SQ_E2, SQ_E7, SQ_G1, SQ_D7 }, { SQ_E4, SQ_E5, SQ_F3, SQ_D5 } },                        /* Elephant Gambit */
    { BLACK, 6, { SQ_E2, SQ_E7, SQ_G1, SQ_B8, SQ_F1, SQ_F7 }, { SQ_E4, SQ_E5, SQ_F3, SQ_C6, SQ_B5, SQ_F5 } }, /* Schliemann / Jaenisch */
    { BLACK, 8, { SQ_E2, SQ_E7, SQ_G1, SQ_G8, SQ_F3, SQ_B8, SQ_E5, SQ_D7 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_F6, SQ_E5, SQ_C6, SQ_C6, SQ_C6 } },                            /* Stafford Gambit */
};

static void add_unique_move(Move *arr, int *cnt, Move mv) {
    if (*cnt >= MAX_MOVES) return;
    for (int i = 0; i < *cnt; i++) {
        if (arr[i] == mv) return;
    }
    arr[(*cnt)++] = mv;
}

bool book_probe(Engine *e, Move *out_move) {
    if (!e->opt_own_book || !e->book_enabled || !e->from_startpos) return false;
    if (e->game_ply >= 64) {
        e->book_enabled = false;
        return false;
    }

    Move legal[MAX_MOVES];
    int n_legal = gen_legal_moves(e, legal);

    Move cands[MAX_MOVES];
    int cand_count = 0;

    uint8_t  stack_flags[128];
    uint64_t stack_used[65];
    stack_used[0] = 0;

    int depth = 0;
    size_t pos = 0;
    int target_depth = e->game_ply;

    while (pos + 1 < KS_BOOK_SIZE) {
        uint8_t b0 = KS_BOOK_DATA[pos];
        uint8_t b1 = KS_BOOK_DATA[pos + 1];
        int from64 = (int)(b0 & 0x3Fu);
        int to64   = (int)(b1 & 0x3Fu);

        if (depth < target_depth) {
            /* Match against game history at same side-to-move parity without reusing moves */
            uint64_t used = stack_used[depth];
            int matched_idx = -1;
            for (int i = (depth & 1); i < target_depth; i += 2) {
                if (used & (UINT64_C(1) << i)) continue;
                Move hm = e->game_hist[i].mv;
                if (move_from(hm) == from64 && move_to(hm) == to64) {
                    matched_idx = i;
                    break;
                }
            }
            if (matched_idx >= 0 && (b0 & 0x80u) == 0 && depth < 63) {
                stack_flags[depth]    = b0;
                stack_used[depth + 1] = used | (UINT64_C(1) << matched_idx);
                depth++;
                pos += 2;
                continue;
            }
        } else {
            /* Reached current game ply: collect strictly legal book candidates */
            for (int k = 0; k < n_legal; k++) {
                Move lm = legal[k];
                if (move_from(lm) == from64 && move_to(lm) == to64) {
                    if ((b1 & 0x80u) == 0) {
                        add_unique_move(cands, &cand_count, lm);
                    }
                    break;
                }
            }
        }

        /* Skip subtree of current node (if it has children) */
        if ((b0 & 0x80u) == 0) {
            int sub_depth = 1;
            pos += 2;
            while (pos + 1 < KS_BOOK_SIZE && sub_depth > 0) {
                uint8_t sb0 = KS_BOOK_DATA[pos];
                pos += 2;
                if ((sb0 & 0x80u) == 0) {
                    if (depth + sub_depth - 1 < 128) stack_flags[depth + sub_depth - 1] = sb0;
                    sub_depth++;
                } else {
                    uint8_t cur = sb0;
                    while (sub_depth > 0 && (cur & 0x40u) != 0) {
                        sub_depth--;
                        if (sub_depth > 0 && depth + sub_depth - 1 < 128) {
                            cur = stack_flags[depth + sub_depth - 1];
                        } else {
                            cur = 0;
                        }
                    }
                    if (sub_depth == 0) break;
                }
            }
        } else {
            pos += 2;
        }

        /* Backtrack up matched ancestor chain while last-sibling bit (0x40) is set */
        uint8_t cur = b0;
        while ((cur & 0x40u) != 0) {
            if (depth == 0) goto done;
            cur = stack_flags[--depth];
        }
    }

done:
    uint32_t rng = (uint32_t)now_ms() ^ (uint32_t)(e->game_ply * 2654435761u) ^ (uint32_t)e->hash;

    /* Gambit Mode: steer into curated White/Black gambit lines (even beyond FRITZ.FBK) */
    if (e->opt_gambit_mode) {
        Move g_cands[MAX_MOVES];
        int g_cnt = 0;

        /* 1. Match explicit curated gambit lines for our side to move */
        for (size_t gi = 0; gi < sizeof(GAMBIT_LINES) / sizeof(GAMBIT_LINES[0]); gi++) {
            const GambitLine *gl = &GAMBIT_LINES[gi];
            if (gl->side != e->stm || e->game_ply >= (int)gl->len) continue;
            bool match = true;
            for (int p = 0; p < e->game_ply; p++) {
                Move hm = e->game_hist[p].mv;
                if (move_from(hm) != gl->from[p] || move_to(hm) != gl->to[p]) {
                    match = false;
                    break;
                }
            }
            if (!match) continue;
            int nf = gl->from[e->game_ply];
            int nt = gl->to[e->game_ply];
            for (int k = 0; k < n_legal; k++) {
                if (move_from(legal[k]) == nf && move_to(legal[k]) == nt) {
                    add_unique_move(g_cands, &g_cnt, legal[k]);
                    break;
                }
            }
        }
        if (g_cnt > 0) {
            *out_move = g_cands[rng % (uint32_t)g_cnt];
            return true;
        }

        /* 2. Dynamic book gambit heuristic: prefer pawn-offer pushes into enemy pawn attacks */
        if (cand_count > 0) {
            Bitboard opp_p = e->bb[e->stm ^ 1u][PT_PAWN];
            Bitboard opp_pa = (e->stm == WHITE) ? black_pawn_attacks_bb(opp_p) : white_pawn_attacks_bb(opp_p);
            for (int k = 0; k < cand_count; k++) {
                Move cm = cands[k];
                if (!move_is_cap(cm) && pc_type(e->board[move_from(cm)]) == PT_PAWN &&
                    (opp_pa & sq_bb(move_to(cm))) != 0) {
                    add_unique_move(g_cands, &g_cnt, cm);
                }
            }
            if (g_cnt > 0) {
                *out_move = g_cands[rng % (uint32_t)g_cnt];
                return true;
            }
        }
    }

    if (cand_count == 0) {
        e->book_enabled = false;
        return false;
    }
    *out_move = cands[rng % (uint32_t)cand_count];
    return true;
}
