#ifndef KS_TABLES_H
#define KS_TABLES_H

#include <stddef.h>
#include <stdint.h>

/* Deterministic SplitMix64 Zobrist hashing keys (native 0..63 squares) */
extern const uint64_t ZOBRIST_PC[16][64];
extern const uint64_t ZOBRIST_CASTLE[16];
extern const uint64_t ZOBRIST_EP[8];
extern const uint64_t ZOBRIST_STM;

/* Authentic 1991 FRITZ.FBK Opening Book (16,132 bytes) */
extern const uint8_t KS_BOOK_DATA[];
extern const size_t  KS_BOOK_SIZE;

#endif /* KS_TABLES_H */
