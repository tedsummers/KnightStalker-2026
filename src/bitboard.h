#ifndef KS_BITBOARD_H
#define KS_BITBOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef uint64_t Bitboard;

typedef struct {
    const Bitboard *attacks;
    Bitboard        mask;
    uint64_t        magic;
    unsigned        shift;
} Magic;

extern Magic    ROOK_MAGIC[64];
extern Magic    BISHOP_MAGIC[64];

extern Bitboard PAWN_ATT[2][64];
extern Bitboard KNIGHT_ATT[64];
extern Bitboard KING_ATT[64];
extern Bitboard BETWEEN_BB[64][64]; /* Squares strictly between s1 and s2 */
extern Bitboard LINE_BB[64][64];    /* Full ray line containing s1 and s2 (0 if not aligned) */
extern Bitboard PASSED_MASK[2][64]; /* Enemy pawn blocking/attacking squares ahead of sq */
extern Bitboard OUTPOST_MASK[2][64];/* Enemy pawn attack-prevention squares for outpost at sq */
extern Bitboard FILE_BB[8];
extern Bitboard RANK_BB[8];
extern Bitboard ADJ_FILES_BB[8];

void bitboard_init(void);

[[nodiscard]] static inline Bitboard sq_bb(int sq) {
    return UINT64_C(1) << sq;
}

[[nodiscard]] static inline int bb_popcount(Bitboard b) {
#if defined(__POPCNT__) || defined(__aarch64__) || defined(__ARM_NEON)
    return __builtin_popcountll(b);
#else
    /* Branchless inline SWAR popcount — avoids slow libgcc __popcountdi2 calls */
    b -= (b >> 1) & UINT64_C(0x5555555555555555);
    b = (b & UINT64_C(0x3333333333333333)) + ((b >> 2) & UINT64_C(0x3333333333333333));
    b = (b + (b >> 4)) & UINT64_C(0x0F0F0F0F0F0F0F0F);
    return (int)((b * UINT64_C(0x0101010101010101)) >> 56);
#endif
}

[[nodiscard]] static inline int bb_lsb(Bitboard b) {
    return __builtin_ctzll(b);
}

static inline int bb_pop_lsb(Bitboard *b) {
    int sq = __builtin_ctzll(*b);
    *b &= *b - 1;
    return sq;
}

[[nodiscard]] static inline bool bb_more_than_one(Bitboard b) {
    return (b & (b - 1)) != 0;
}

[[nodiscard]] static inline Bitboard rook_attacks(int sq, Bitboard occ) {
    const Magic *m = &ROOK_MAGIC[sq];
    return m->attacks[((occ & m->mask) * m->magic) >> m->shift];
}

[[nodiscard]] static inline Bitboard bishop_attacks(int sq, Bitboard occ) {
    const Magic *m = &BISHOP_MAGIC[sq];
    return m->attacks[((occ & m->mask) * m->magic) >> m->shift];
}

[[nodiscard]] static inline Bitboard queen_attacks(int sq, Bitboard occ) {
    return rook_attacks(sq, occ) | bishop_attacks(sq, occ);
}

[[nodiscard]] static inline Bitboard shift_north(Bitboard b) { return b << 8; }
[[nodiscard]] static inline Bitboard shift_south(Bitboard b) { return b >> 8; }
[[nodiscard]] static inline Bitboard shift_east(Bitboard b)  { return (b & UINT64_C(0xFEFEFEFEFEFEFEFE)) >> 1; }
[[nodiscard]] static inline Bitboard shift_west(Bitboard b)  { return (b & UINT64_C(0x7F7F7F7F7F7F7F7F)) << 1; }

/* Pawn attack spans for an entire pawn bitboard in 2 shifts */
[[nodiscard]] static inline Bitboard white_pawn_attacks_bb(Bitboard p) {
    return ((p & UINT64_C(0xFEFEFEFEFEFEFEFE)) << 7) |
           ((p & UINT64_C(0x7F7F7F7F7F7F7F7F)) << 9);
}

[[nodiscard]] static inline Bitboard black_pawn_attacks_bb(Bitboard p) {
    return ((p & UINT64_C(0x7F7F7F7F7F7F7F7F)) >> 7) |
           ((p & UINT64_C(0xFEFEFEFEFEFEFEFE)) >> 9);
}

#endif /* KS_BITBOARD_H */
