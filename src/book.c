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
 */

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
            /* Reached current game ply: collect strictly legal playable candidate */
            if ((b1 & 0x80u) == 0 && cand_count < MAX_MOVES) {
                for (int k = 0; k < n_legal; k++) {
                    Move lm = legal[k];
                    if (move_from(lm) == from64 && move_to(lm) == to64) {
                        /* Deduplicate identical candidates from transposed book paths */
                        bool dup = false;
                        for (int j = 0; j < cand_count; j++) {
                            if (cands[j] == lm) { dup = true; break; }
                        }
                        if (!dup) cands[cand_count++] = lm;
                        break;
                    }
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
    if (cand_count == 0) {
        e->book_enabled = false;
        return false;
    }
    uint32_t rng = (uint32_t)now_ms() ^ (uint32_t)(e->game_ply * 2654435761u);
    *out_move = cands[rng % (uint32_t)cand_count];
    return true;
}
