#ifndef KS_TT_H
#define KS_TT_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__) || defined(__clang__)
#define KS_LIKELY(x)   __builtin_expect(!!(x), 1)
#define KS_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define KS_LIKELY(x)   (x)
#define KS_UNLIKELY(x) (x)
#endif

enum TTBound : uint8_t {
    TT_NONE  = 0,
    TT_UPPER = 1,
    TT_LOWER = 2,
    TT_EXACT = 3,
};

constexpr int16_t TT_EVAL_NONE = -8192;
constexpr int     MAX_HASH_MB  = (sizeof(size_t) >= 8) ? 8192 : 1024;

typedef struct {
    _Atomic uint64_t key_xor; /* Hyatt lockless XOR: hash ^ data */
    _Atomic uint64_t data;    /* Packed: move(16)|score(16)|eval(14)|depth(8)|bound(2)|age(8) */
} TTEntry;

typedef struct {
    alignas(64) TTEntry entries[4]; /* 4 * 16 = 64 bytes = 1 cache line */
} TTBucket;
static_assert(sizeof(TTBucket) == 64 && alignof(TTBucket) == 64, "TTBucket must be 64-byte aligned");

typedef struct {
    TTBucket *buckets;
    size_t    bucket_mask; /* bucket_count - 1 (power of 2) */
    size_t    bucket_count;
    uint8_t   generation;  /* 6-bit age (0..63) */
} TranspositionTable;

typedef struct {
    uint16_t move;
    int16_t  score;
    int16_t  static_eval;
    int8_t   depth;
    uint8_t  bound;
} TTProbeResult;

void tt_init(TranspositionTable *tt, size_t mb);
void tt_free(TranspositionTable *tt);
void tt_clear(TranspositionTable *tt);
void tt_new_search(TranspositionTable *tt);
bool tt_probe(const TranspositionTable *tt, uint64_t key, int ply, TTProbeResult *out);
void tt_store(TranspositionTable *tt, uint64_t key, int ply, int depth, uint8_t bound,
              int16_t score, int16_t static_eval, uint16_t move);
int  tt_hashfull(const TranspositionTable *tt);

static inline void tt_prefetch(const TranspositionTable *tt, uint64_t key) {
#if defined(__GNUC__) || defined(__clang__)
    if (KS_LIKELY(tt && tt->buckets)) {
        __builtin_prefetch(&tt->buckets[key & tt->bucket_mask], 0, 1);
    }
#else
    (void)tt;
    (void)key;
#endif
}

#endif /* KS_TT_H */
