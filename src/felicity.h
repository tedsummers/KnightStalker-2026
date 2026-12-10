#ifndef KS_FELICITY_H
#define KS_FELICITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool valid;          /* true if position was found in Felicity tables */
    int  wdl;            /* +1 = win (mating), 0 = draw, -1 = loss (mated) */
    int  dtm_plies;      /* exact plies to mate (>= 0) */
    int  dtm_moves;      /* full moves to mate: (dtm_plies + 1) / 2 */
    bool fifty_safe;     /* true if draw or halfmove_clock + dtm_plies <= 100 */
    char best_move[8];   /* UCI coordinate string, e.g. "f4f5" or "f7f8q" */
    char pv[2048];       /* space-separated UCI moves of exact shortest-mate PV */
    int  pv_len;         /* number of moves in pv */
} FelicityResult;

#ifdef __cplusplus
extern "C" {
#endif

bool felicity_available(void);
int  felicity_init(const char *path);
void felicity_free(void);
int  felicity_num_tables(void);
bool felicity_probe(const char *fen, int halfmove_clock, bool want_pv, FelicityResult *out);

#ifdef __cplusplus
}
#endif

#endif /* KS_FELICITY_H */
