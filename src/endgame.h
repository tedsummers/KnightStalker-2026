#ifndef KS_ENDGAME_H
#define KS_ENDGAME_H

#include <stdbool.h>
#include <stdint.h>

struct Engine;

/* Initialize 24 KB exact KPK retrograde bitbase (safe to call multiple times via pthread_once) */
void endgame_init(void);

/* Exact KPK lookup: white_stm=true if strong side (White) is to move.
 * All squares in 0..63 (A1=0..H8=63), White pawn on rank 1..6. */
bool kpk_is_win(int wk64, int bk64, int wp64, bool white_stm);

/* Specialized endgame evaluation override (returns true and writes exact/scaled score if matched) */
bool endgame_eval(const struct Engine *e, int16_t *out_score);

#endif /* KS_ENDGAME_H */
