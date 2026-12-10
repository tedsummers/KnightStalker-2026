#include "felicity.h"
#include <string.h>

bool felicity_available(void) { return false; }
int  felicity_init(const char *path) { (void)path; return 0; }
void felicity_free(void) {}
int  felicity_num_tables(void) { return 0; }
bool felicity_probe(const char *fen, int halfmove_clock, bool want_pv, FelicityResult *out) {
    (void)fen; (void)halfmove_clock; (void)want_pv;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}
