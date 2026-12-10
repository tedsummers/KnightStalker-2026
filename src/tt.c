#define _POSIX_C_SOURCE 200809L
#include "tt.h"
#include "knightstalker.h"
#include <stdlib.h>
#include <string.h>

static inline uint64_t pack_tt_data(uint16_t move, int16_t score, int16_t static_eval,
                                    int depth, uint8_t bound, uint8_t age) {
    if (static_eval != TT_EVAL_NONE) {
        if (static_eval > 8191)  static_eval = 8191;
        if (static_eval < -8191) static_eval = -8191;
    }
    int d_enc = depth + 4;
    if (d_enc < 0)   d_enc = 0;
    if (d_enc > 255) d_enc = 255;

    uint64_t d = 0;
    d |= (uint64_t)move;                                          /* bits  0..15 (16) */
    d |= ((uint64_t)(uint16_t)score) << 16;                       /* bits 16..31 (16) */
    d |= ((uint64_t)((uint32_t)(static_eval & 0x3FFF))) << 32;    /* bits 32..45 (14) */
    d |= ((uint64_t)(d_enc & 0xFF)) << 46;                        /* bits 46..53 ( 8) */
    d |= ((uint64_t)(bound & 0x03u)) << 54;                       /* bits 54..55 ( 2) */
    d |= ((uint64_t)(age & 0x3Fu)) << 56;                         /* bits 56..61 ( 6) */
    return d;
}

static inline void unpack_tt_data(uint64_t d, TTProbeResult *out, uint8_t *out_age) {
    out->move  = (uint16_t)(d & 0xFFFFu);
    out->score = (int16_t)(uint16_t)((d >> 16) & 0xFFFFu);
    int32_t ev = (int32_t)((d >> 32) & 0x3FFFu);
    if (ev & 0x2000) ev |= ~0x3FFF; /* sign-extend 14-bit signed int */
    out->static_eval = (int16_t)ev;
    out->depth = (int8_t)((int)((d >> 46) & 0xFFu) - 4);
    out->bound = (uint8_t)((d >> 54) & 0x03u);
    if (out_age) *out_age = (uint8_t)((d >> 56) & 0x3Fu);
}

static inline int16_t score_to_tt(int16_t score, int ply) {
    if (score >= SCORE_MATE_IN_MAX)  return (int16_t)(score + ply);
    if (score <= -SCORE_MATE_IN_MAX) return (int16_t)(score - ply);
    return score;
}

static inline int16_t score_from_tt(int16_t score, int ply) {
    if (score >= SCORE_MATE_IN_MAX)  return (int16_t)(score - ply);
    if (score <= -SCORE_MATE_IN_MAX) return (int16_t)(score + ply);
    return score;
}

void tt_init(TranspositionTable *tt, size_t mb) {
    tt_free(tt);
    if (mb < 1) mb = 1;
    if (mb > (size_t)MAX_HASH_MB) mb = (size_t)MAX_HASH_MB;

    size_t bytes = mb * (size_t)1024u * (size_t)1024u;
    size_t count = bytes / sizeof(TTBucket);
    size_t pow2 = 1;
    while ((pow2 << 1) <= count) pow2 <<= 1;
    if (pow2 < 1024) pow2 = 1024;

    void *mem = nullptr;
    while (pow2 >= 1024) {
        size_t alloc_bytes = pow2 * sizeof(TTBucket);
        /* For large allocations (>= 64 MB), calloc uses demand-zeroed page-aligned mmap (instant) */
        if (alloc_bytes >= (size_t)64u * 1024u * 1024u) {
            mem = calloc(pow2, sizeof(TTBucket));
            if (mem && (((uintptr_t)mem & 63u) != 0)) {
                free(mem);
                mem = nullptr;
            }
        }
        if (!mem) {
            if (posix_memalign(&mem, 64, alloc_bytes) == 0 && mem) {
                memset(mem, 0, alloc_bytes);
            } else {
                mem = nullptr;
            }
        }
        if (mem) break;
        pow2 >>= 1; /* Gracefully step down if system RAM is insufficient */
    }

    tt->buckets      = (TTBucket *)mem;
    tt->bucket_count = mem ? pow2 : 0;
    tt->bucket_mask  = mem ? (pow2 - 1u) : 0;
    tt->generation   = 0;
}

void tt_free(TranspositionTable *tt) {
    if (tt->buckets) {
        free(tt->buckets);
        tt->buckets = nullptr;
    }
    tt->bucket_count = 0;
    tt->bucket_mask  = 0;
}

void tt_clear(TranspositionTable *tt) {
    if (tt->buckets && tt->bucket_count > 0) {
        memset(tt->buckets, 0, tt->bucket_count * sizeof(TTBucket));
    }
    tt->generation = 0;
}

void tt_new_search(TranspositionTable *tt) {
    tt->generation = (uint8_t)((tt->generation + 1u) & 0x3Fu);
}

bool tt_probe(const TranspositionTable *tt, uint64_t key, int ply, TTProbeResult *out) {
    if (KS_UNLIKELY(!tt->buckets)) return false;
    const TTBucket *bucket = &tt->buckets[key & tt->bucket_mask];
    for (int i = 0; i < 4; i++) {
        uint64_t d = atomic_load_explicit(&bucket->entries[i].data, memory_order_relaxed);
        uint64_t k = atomic_load_explicit(&bucket->entries[i].key_xor, memory_order_relaxed);
        if ((k ^ d) == key && d != 0) {
            unpack_tt_data(d, out, nullptr);
            if (out->bound != TT_NONE) {
                out->score = score_from_tt(out->score, ply);
                return true;
            }
        }
    }
    return false;
}

void tt_store(TranspositionTable *tt, uint64_t key, int ply, int depth, uint8_t bound,
              int16_t score, int16_t static_eval, uint16_t move) {
    if (KS_UNLIKELY(!tt->buckets)) return;
    TTBucket *bucket = &tt->buckets[key & tt->bucket_mask];
    uint8_t cur_gen = tt->generation;

    int replace_idx = 0;
    int lowest_prio = 0x7FFFFFFF;

    for (int i = 0; i < 4; i++) {
        uint64_t d = atomic_load_explicit(&bucket->entries[i].data, memory_order_relaxed);
        uint64_t k = atomic_load_explicit(&bucket->entries[i].key_xor, memory_order_relaxed);
        if (d == 0) {
            replace_idx = i;
            break;
        }
        TTProbeResult existing;
        uint8_t age = 0;
        unpack_tt_data(d, &existing, &age);
        if ((k ^ d) == key) {
            if (move == 0 && existing.move != 0) move = existing.move;
            if (bound != TT_EXACT && age == cur_gen && existing.depth > depth + 3) {
                return;
            }
            replace_idx = i;
            break;
        }
        int age_diff = (int)((cur_gen - age) & 0x3Fu);
        int prio = (int)existing.depth - age_diff * 8;
        if (prio < lowest_prio) {
            lowest_prio = prio;
            replace_idx = i;
        }
    }

    int16_t stored_score = score_to_tt(score, ply);
    uint64_t new_data = pack_tt_data(move, stored_score, static_eval, depth, bound, cur_gen);
    atomic_store_explicit(&bucket->entries[replace_idx].data, new_data, memory_order_relaxed);
    atomic_store_explicit(&bucket->entries[replace_idx].key_xor, key ^ new_data, memory_order_relaxed);
}

int tt_hashfull(const TranspositionTable *tt) {
    if (!tt->buckets || tt->bucket_count < 250) return 0;
    int used = 0;
    uint8_t cur_gen = tt->generation;
    for (int b = 0; b < 250; b++) {
        for (int i = 0; i < 4; i++) {
            uint64_t d = atomic_load_explicit(&tt->buckets[b].entries[i].data, memory_order_relaxed);
            if (d != 0) {
                uint8_t age = (uint8_t)((d >> 56) & 0x3Fu);
                uint8_t bnd = (uint8_t)((d >> 54) & 0x03u);
                if (bnd != TT_NONE && age == cur_gen) used++;
            }
        }
    }
    return used;
}
