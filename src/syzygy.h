#ifndef KS_SYZYGY_H
#define KS_SYZYGY_H

#include <stdbool.h>
#include <stdint.h>

struct Engine;

/* TB score constants (well below SCORE_MATE_IN_MAX = 30700, well above normal eval) */
constexpr int16_t TB_SCORE_WIN  = 29000;
constexpr int16_t TB_SCORE_LOSS = -29000;

bool     syzygy_init(const char *path);
void     syzygy_free(void);
unsigned syzygy_largest(void);

/* In-search WDL probe (thread-safe via Fathom; returns true on TB hit). */
bool     syzygy_probe_wdl(const struct Engine *e, int ply, int16_t *out_score, uint8_t *out_bound);

/* Root DTZ/WDL probe (single-threaded at root; returns true if an authoritative TB move is found). */
bool     syzygy_probe_root(const struct Engine *e, uint16_t *out_move, int16_t *out_score, int *out_dtz);

#endif /* KS_SYZYGY_H */
