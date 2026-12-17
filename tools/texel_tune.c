#define _POSIX_C_SOURCE 200809L
#define KS_TEXEL_TRACE

#include "../src/knightstalker.h"
#include "../src/eval.c"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * KnightStalker 2026 — Multi-Threaded Sparse-Trace Texel Tuner (Adam)
 * ============================================================================ */

typedef struct {
    uint16_t idx;
    int8_t   c_mg;
    int8_t   c_eg;
} SparseCoeff;

typedef struct {
    uint32_t offset;
    uint16_t count;
    int16_t  fixed_mg;
    int16_t  fixed_eg;
    uint8_t  phase;
    float    eg_scale;
    float    target;   /* White perspective: 1.0 = W win, 0.5 = draw, 0.0 = B win */
} TunePos;

static TunePos     *g_positions = nullptr;
static SparseCoeff *g_coeffs    = nullptr;
static size_t       g_num_pos   = 0;
static size_t       g_num_train = 0;

static double g_w_mg[TP_TOTAL];
static double g_w_eg[TP_TOTAL];
static double g_m_mg[TP_TOTAL], g_v_mg[TP_TOTAL];
static double g_m_eg[TP_TOTAL], g_v_eg[TP_TOTAL];

static void load_weights_from_header(void) {
    memset(g_w_mg, 0, sizeof(g_w_mg));
    memset(g_w_eg, 0, sizeof(g_w_eg));
    for (int i = 0; i < 5; i++) {
        g_w_mg[TP_MAT + i] = MAT_MG[i];
        g_w_eg[TP_MAT + i] = MAT_EG[i];
    }
    for (int pt = 0; pt < 6; pt++) {
        for (int sq = 0; sq < 64; sq++) {
            g_w_mg[TP_PST + pt * 64 + sq] = MG_PST[pt][sq];
            g_w_eg[TP_PST + pt * 64 + sq] = EG_PST[pt][sq];
        }
    }
    for (int i = 0; i < 9; i++)  { g_w_mg[TP_MOB_N + i] = MOB_N_MG[i]; g_w_eg[TP_MOB_N + i] = MOB_N_EG[i]; }
    for (int i = 0; i < 14; i++) { g_w_mg[TP_MOB_B + i] = MOB_B_MG[i]; g_w_eg[TP_MOB_B + i] = MOB_B_EG[i]; }
    for (int i = 0; i < 15; i++) { g_w_mg[TP_MOB_R + i] = MOB_R_MG[i]; g_w_eg[TP_MOB_R + i] = MOB_R_EG[i]; }
    for (int i = 0; i < 28; i++) { g_w_mg[TP_MOB_Q + i] = MOB_Q_MG[i]; g_w_eg[TP_MOB_Q + i] = MOB_Q_EG[i]; }
    for (int i = 0; i < 8; i++) {
        g_w_mg[TP_PASSED + i]    = PASSED_MG[i];    g_w_eg[TP_PASSED + i]    = PASSED_EG[i];
        g_w_mg[TP_CONNECTED + i] = CONNECTED_MG[i]; g_w_eg[TP_CONNECTED + i] = CONNECTED_EG[i];
        g_w_mg[TP_PHALANX + i]   = PHALANX_MG[i];   g_w_eg[TP_PHALANX + i]   = PHALANX_EG[i];
        g_w_mg[TP_CANDIDATE + i] = CANDIDATE_MG[i]; g_w_eg[TP_CANDIDATE + i] = CANDIDATE_EG[i];
    }
    for (int i = 0; i < 5; i++) g_w_mg[TP_STORM + i] = STORM_PEN[i];
    for (int i = 0; i < ES_COUNT; i++) {
        g_w_mg[TP_SCALAR + i] = SCALAR_MG[i];
        g_w_eg[TP_SCALAR + i] = SCALAR_EG[i];
    }
}

static void init_weights_clean(void) {
    memset(g_w_mg, 0, sizeof(g_w_mg));
    memset(g_w_eg, 0, sizeof(g_w_eg));
    static const double base_mat[5] = { 100.0, 320.0, 330.0, 500.0, 950.0 };
    for (int i = 0; i < 5; i++) {
        g_w_mg[TP_MAT + i] = base_mat[i];
        g_w_eg[TP_MAT + i] = base_mat[i];
    }
    g_w_mg[TP_SCALAR + ES_TEMPO] = 12.0;
    g_w_eg[TP_SCALAR + ES_TEMPO] = 12.0;
}

static inline double eval_linear(const TunePos *pos) {
    double mg = pos->fixed_mg;
    double eg = pos->fixed_eg;
    const SparseCoeff *c = &g_coeffs[pos->offset];
    for (uint16_t i = 0; i < pos->count; i++) {
        uint16_t idx = c[i].idx;
        if (c[i].c_mg) mg += (double)c[i].c_mg * g_w_mg[idx];
        if (c[i].c_eg) eg += (double)c[i].c_eg * g_w_eg[idx];
    }
    eg *= (double)pos->eg_scale;
    double ph = (double)pos->phase;
    return (mg * ph + eg * (24.0 - ph)) / 24.0;
}

static inline double sigmoid(double x) {
    return 1.0 / (1.0 + exp(-x));
}

typedef struct {
    size_t start;
    size_t end;
    double k_scale;
    double loss_sum;
    double grad_mg[TP_TOTAL];
    double grad_eg[TP_TOTAL];
} WorkerCtx;

static void *grad_worker(void *arg) {
    WorkerCtx *ctx = (WorkerCtx *)arg;
    memset(ctx->grad_mg, 0, sizeof(ctx->grad_mg));
    memset(ctx->grad_eg, 0, sizeof(ctx->grad_eg));
    double loss = 0.0;
    double ks = ctx->k_scale;

    for (size_t i = ctx->start; i < ctx->end; i++) {
        const TunePos *pos = &g_positions[i];
        double ev = eval_linear(pos);
        double sig = sigmoid(ev * ks);
        double diff = sig - (double)pos->target;
        loss += diff * diff;

        /* d/d(ev) [(sig - target)^2] = 2 * diff * sig * (1 - sig) * ks */
        double d_ev = 2.0 * diff * sig * (1.0 - sig) * ks;
        double ph = (double)pos->phase / 24.0;
        double d_mg = d_ev * ph;
        double d_eg = d_ev * (1.0 - ph) * (double)pos->eg_scale;

        const SparseCoeff *c = &g_coeffs[pos->offset];
        for (uint16_t j = 0; j < pos->count; j++) {
            uint16_t idx = c[j].idx;
            if (c[j].c_mg) ctx->grad_mg[idx] += d_mg * (double)c[j].c_mg;
            if (c[j].c_eg) ctx->grad_eg[idx] += d_eg * (double)c[j].c_eg;
        }
    }
    ctx->loss_sum = loss;
    return nullptr;
}

static double compute_mse(size_t start, size_t end, double k_scale) {
    double sum = 0.0;
    for (size_t i = start; i < end; i++) {
        double ev = eval_linear(&g_positions[i]);
        double diff = sigmoid(ev * k_scale) - (double)g_positions[i].target;
        sum += diff * diff;
    }
    return sum / (double)(end - start);
}

static double find_optimal_k(void) {
    double lo = 0.001, hi = 0.020;
    for (int iter = 0; iter < 40; iter++) {
        double m1 = lo + (hi - lo) / 3.0;
        double m2 = hi - (hi - lo) / 3.0;
        double l1 = compute_mse(0, g_num_train < 200000 ? g_num_train : 200000, m1);
        double l2 = compute_mse(0, g_num_train < 200000 ? g_num_train : 200000, m2);
        if (l1 < l2) hi = m2;
        else         lo = m1;
    }
    return 0.5 * (lo + hi);
}

static void zero_fixed_slots(void) {
    /* Pawn PST ranks 0 and 7 are unused */
    for (int sq = 0; sq < 8; sq++) {
        g_w_mg[TP_PST + sq] = 0; g_w_eg[TP_PST + sq] = 0;
        g_w_mg[TP_PST + 56 + sq] = 0; g_w_eg[TP_PST + 56 + sq] = 0;
    }
    g_w_mg[TP_PASSED + 0] = 0; g_w_eg[TP_PASSED + 0] = 0;
    g_w_mg[TP_PASSED + 7] = 0; g_w_eg[TP_PASSED + 7] = 0;
    g_w_mg[TP_CONNECTED + 0] = 0; g_w_eg[TP_CONNECTED + 0] = 0;
    g_w_mg[TP_CONNECTED + 7] = 0; g_w_eg[TP_CONNECTED + 7] = 0;
    g_w_mg[TP_PHALANX + 0] = 0; g_w_eg[TP_PHALANX + 0] = 0;
    g_w_mg[TP_PHALANX + 7] = 0; g_w_eg[TP_PHALANX + 7] = 0;
    g_w_mg[TP_CANDIDATE + 0] = 0; g_w_eg[TP_CANDIDATE + 0] = 0;
    g_w_mg[TP_CANDIDATE + 1] = 0; g_w_eg[TP_CANDIDATE + 1] = 0;
    g_w_mg[TP_CANDIDATE + 6] = 0; g_w_eg[TP_CANDIDATE + 6] = 0;
    g_w_mg[TP_CANDIDATE + 7] = 0; g_w_eg[TP_CANDIDATE + 7] = 0;
    g_w_mg[TP_STORM + 0] = 0; g_w_mg[TP_STORM + 1] = 0;
}

static void write_eval_params_header(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) { perror("fopen"); exit(1); }

    fprintf(f, "#ifndef KS_EVAL_PARAMS_H\n#define KS_EVAL_PARAMS_H\n\n#include <stdint.h>\n\n");
    fprintf(f, "/* ============================================================================\n");
    fprintf(f, " * KnightStalker 2026 — Texel-Tuned Evaluation Parameters (MG / EG)\n");
    fprintf(f, " * Auto-generated by tools/texel_tune.c on %zu quiet labeled positions\n", g_num_pos);
    fprintf(f, " * ============================================================================ */\n\n");

    fprintf(f, "static const int16_t MAT_MG[6] = { %4d, %4d, %4d, %4d, %4d, 0 };\n",
            (int)llround(g_w_mg[TP_MAT + 0]), (int)llround(g_w_mg[TP_MAT + 1]),
            (int)llround(g_w_mg[TP_MAT + 2]), (int)llround(g_w_mg[TP_MAT + 3]),
            (int)llround(g_w_mg[TP_MAT + 4]));
    fprintf(f, "static const int16_t MAT_EG[6] = { %4d, %4d, %4d, %4d, %4d, 0 };\n\n",
            (int)llround(g_w_eg[TP_MAT + 0]), (int)llround(g_w_eg[TP_MAT + 1]),
            (int)llround(g_w_eg[TP_MAT + 2]), (int)llround(g_w_eg[TP_MAT + 3]),
            (int)llround(g_w_eg[TP_MAT + 4]));

    static const char *pnames[6] = { "Pawn", "Knight", "Bishop", "Rook", "Queen", "King" };
    for (int phase_i = 0; phase_i < 2; phase_i++) {
        fprintf(f, "static const int16_t %s_PST[6][64] = {\n", phase_i == 0 ? "MG" : "EG");
        const double *w = (phase_i == 0) ? g_w_mg : g_w_eg;
        for (int pt = 0; pt < 6; pt++) {
            fprintf(f, "    /* %s %s */\n    {\n", pnames[pt], phase_i == 0 ? "MG" : "EG");
            for (int r = 0; r < 8; r++) {
                fprintf(f, "       ");
                for (int c = 0; c < 8; c++) {
                    int val = (int)llround(w[TP_PST + pt * 64 + r * 8 + c]);
                    fprintf(f, "%4d,", val);
                }
                fprintf(f, "\n");
            }
            fprintf(f, "    },\n");
        }
        fprintf(f, "};\n\n");
    }

    static const struct { const char *name; int base; int len; } mobs[4] = {
        { "MOB_N", TP_MOB_N, 9 }, { "MOB_B", TP_MOB_B, 14 },
        { "MOB_R", TP_MOB_R, 15 }, { "MOB_Q", TP_MOB_Q, 28 },
    };
    for (int m = 0; m < 4; m++) {
        for (int ph = 0; ph < 2; ph++) {
            const double *w = (ph == 0) ? g_w_mg : g_w_eg;
            fprintf(f, "static const int16_t %s_%s[%d] = { ", mobs[m].name, ph == 0 ? "MG" : "EG", mobs[m].len);
            for (int i = 0; i < mobs[m].len; i++) {
                fprintf(f, "%d%s", (int)llround(w[mobs[m].base + i]), (i + 1 < mobs[m].len) ? ", " : "");
            }
            fprintf(f, " };\n");
        }
    }
    fprintf(f, "\n");

    static const struct { const char *name; int base; } p_arrs[4] = {
        { "PASSED", TP_PASSED }, { "CONNECTED", TP_CONNECTED },
        { "PHALANX", TP_PHALANX }, { "CANDIDATE", TP_CANDIDATE },
    };
    for (int a = 0; a < 4; a++) {
        for (int ph = 0; ph < 2; ph++) {
            const double *w = (ph == 0) ? g_w_mg : g_w_eg;
            fprintf(f, "static const int16_t %s_%s[8] = { ", p_arrs[a].name, ph == 0 ? "MG" : "EG");
            for (int i = 0; i < 8; i++) {
                fprintf(f, "%d%s", (int)llround(w[p_arrs[a].base + i]), (i + 1 < 8) ? ", " : "");
            }
            fprintf(f, " };\n");
        }
    }
    fprintf(f, "static const int16_t STORM_PEN[5] = { ");
    for (int i = 0; i < 5; i++) {
        fprintf(f, "%d%s", (int)llround(g_w_mg[TP_STORM + i]), (i + 1 < 5) ? ", " : "");
    }
    fprintf(f, " };\n\n");

    static const char *snames[ES_COUNT] = {
        "ES_DOUBLED", "ES_ISO", "ES_ISO_OPEN", "ES_BACKWARD", "ES_BACKWARD_OPEN",
        "ES_PASSED_DEF", "ES_CONN_PASSER", "ES_ROOK_BEHIND_PASS", "ES_ROOK_FRONT_PASS",
        "ES_OPP_ROOK_BEHIND", "ES_PASS_KPROX_OPP", "ES_PASS_KPROX_OWN",
        "ES_PASS_FREE", "ES_PASS_CLEAR", "ES_PASS_BLOCKADED",
        "ES_PASS_STOP_DEF", "ES_PASS_STOP_ATT", "ES_PASS_SAFE_PATH",
        "ES_OUTPOST_SUPP", "ES_OUTPOST_UNSUPP",
        "ES_BISHOP_PAIR", "ES_BAD_BISHOP", "ES_CONN_ROOK", "ES_ROOK_OPEN",
        "ES_ROOK_SEMI", "ES_ROOK_7TH", "ES_SHIELD_R1", "ES_SHIELD_R2",
        "ES_SHIELD_FAR", "ES_SHIELD_OPEN", "ES_SHIELD_SEMI",
        "ES_THREAT_PAWN_MINOR", "ES_THREAT_PAWN_ROOK", "ES_THREAT_PAWN_QUEEN",
        "ES_THREAT_MINOR_ROOK", "ES_THREAT_MINOR_QUEEN", "ES_THREAT_ROOK_QUEEN",
        "ES_THREAT_HANGING", "ES_THREAT_HANGING_PAWN",
        "ES_THREAT_MINOR_PAWN", "ES_THREAT_ROOK_PAWN", "ES_THREAT_ROOK_MINOR",
        "ES_THREAT_PAWN_PUSH",
        "ES_SAFE_CHECK_N", "ES_SAFE_CHECK_B", "ES_SAFE_CHECK_R", "ES_SAFE_CHECK_Q",
        "ES_KNIGHT_PAWN_ADJ", "ES_ROOK_PAWN_ADJ",
        "ES_BISHOP_OUTPOST_SUPP", "ES_BISHOP_OUTPOST_UNSUPP",
        "ES_MINOR_PROT_PAWN", "ES_ROOK_QUEEN_BATTERY",
        "ES_KNIGHT_PAIR", "ES_ROOK_PAIR", "ES_BISHOP_RAMMED", "ES_BISHOP_OPP_PAWN", "ES_KING_PAWNLESS_FLANK",
        "ES_TEMPO"
    };

    fprintf(f, "enum EvalScalarIdx : int {\n");
    for (int i = 0; i < ES_COUNT; i++) fprintf(f, "    %s%s,\n", snames[i], i == 0 ? " = 0" : "");
    fprintf(f, "    ES_COUNT\n};\n\n");

    for (int ph = 0; ph < 2; ph++) {
        const double *w = (ph == 0) ? g_w_mg : g_w_eg;
        fprintf(f, "static const int16_t SCALAR_%s[ES_COUNT] = {\n", ph == 0 ? "MG" : "EG");
        for (int i = 0; i < ES_COUNT; i++) {
            fprintf(f, "    /* %-21s */ %4d,\n", snames[i], (int)llround(w[TP_SCALAR + i]));
        }
        fprintf(f, "};\n\n");
    }

    fprintf(f, "#endif /* KS_EVAL_PARAMS_H */\n");
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <quiet-labeled.epd> <out_eval_params.h> [epochs=300] [threads=16]\n", argv[0]);
        return 1;
    }
    const char *epd_path = argv[1];
    const char *out_path = argv[2];
    int epochs  = (argc >= 4) ? atoi(argv[3]) : 300;
    int threads = (argc >= 5) ? atoi(argv[4]) : 16;
    if (threads < 1) threads = 1;
    if (threads > 32) threads = 32;

    bitboard_init();
    endgame_init();
    load_weights_from_header();

    FILE *fp = fopen(epd_path, "r");
    if (!fp) { perror("fopen epd"); return 1; }

    size_t cap_pos   = 1500000;
    size_t cap_coeff = 80000000;
    g_positions = malloc(cap_pos * sizeof(TunePos));
    g_coeffs    = malloc(cap_coeff * sizeof(SparseCoeff));
    if (!g_positions || !g_coeffs) { fprintf(stderr, "OOM\n"); return 1; }

    Engine *e = calloc(1, sizeof(Engine));
    EvalTraceFull tr;
    char line[512];
    size_t coeff_used = 0;
    int max_err = 0;

    printf("Loading & tracing %s...\n", epd_path);
    while (fgets(line, sizeof(line), fp)) {
        char *c9 = strstr(line, "c9 \"");
        if (!c9) continue;
        float target = -1.0f;
        if (strncmp(c9 + 4, "1-0", 3) == 0) target = 1.0f;
        else if (strncmp(c9 + 4, "0-1", 3) == 0) target = 0.0f;
        else if (strncmp(c9 + 4, "1/2-1/2", 7) == 0) target = 0.5f;
        else continue;

        /* Terminate FEN before c9 */
        char *end = c9;
        while (end > line && (end[-1] == ' ' || end[-1] == '\t')) end--;
        *end = '\0';

        if (!board_set_fen(e, line)) continue;
        memset(&tr, 0, sizeof(tr));
        g_trace = &tr;
        int16_t raw_sc = eval_position(e);
        g_trace = nullptr;
        if (tr.has_override) continue;

        if (g_num_pos >= cap_pos) {
            cap_pos *= 2;
            g_positions = realloc(g_positions, cap_pos * sizeof(TunePos));
        }
        if (coeff_used + TP_TOTAL >= cap_coeff) {
            cap_coeff *= 2;
            g_coeffs = realloc(g_coeffs, cap_coeff * sizeof(SparseCoeff));
        }

        TunePos *pos = &g_positions[g_num_pos];
        pos->offset   = (uint32_t)coeff_used;
        pos->fixed_mg = (int16_t)tr.fixed_mg;
        pos->fixed_eg = (int16_t)tr.fixed_eg;
        pos->phase    = (uint8_t)tr.phase;
        pos->eg_scale = tr.eg_scale;
        pos->target   = target;

        uint16_t cnt = 0;
        for (int idx = 0; idx < TP_TOTAL; idx++) {
            if (tr.coeff_mg[idx] != 0 || tr.coeff_eg[idx] != 0) {
                g_coeffs[coeff_used++] = (SparseCoeff){
                    .idx  = (uint16_t)idx,
                    .c_mg = (int8_t)tr.coeff_mg[idx],
                    .c_eg = (int8_t)tr.coeff_eg[idx],
                };
                cnt++;
            }
        }
        pos->count = cnt;

        if (g_num_pos < 2000 && tr.eg_scale == 1.0f) {
            double lin = eval_linear(pos);
            int w_sc = (tr.stm == WHITE) ? (int)raw_sc : -(int)raw_sc;
            int err = abs((int)llround(lin) - w_sc);
            if (err > max_err) max_err = err;
        }
        g_num_pos++;
    }
    fclose(fp);
    free(e);

    g_num_train = (g_num_pos * 9) / 10; /* 90% train, 10% validation */
    printf("Loaded %zu positions (%zu train, %zu val, %.1f avg coeffs/pos, trace max_err=%d cp)\n",
           g_num_pos, g_num_train, g_num_pos - g_num_train,
           (double)coeff_used / (double)g_num_pos, max_err);

    init_weights_clean();

    double k_scale = find_optimal_k();
    double init_train = compute_mse(0, g_num_train, k_scale);
    double init_val   = compute_mse(g_num_train, g_num_pos, k_scale);
    printf("Optimal k_scale = %.6f (K = %.4f)\n", k_scale, k_scale * 400.0 / log(10.0));
    printf("Initial MSE: train=%.6f  val=%.6f\n", init_train, init_val);

    WorkerCtx *ctxs = calloc((size_t)threads, sizeof(WorkerCtx));
    pthread_t *tids = calloc((size_t)threads, sizeof(pthread_t));

    const double beta1 = 0.9, beta2 = 0.999, eps = 1e-8;
    double b1t = 1.0, b2t = 1.0;

    for (int ep = 1; ep <= epochs; ep++) {
        double lr = 2.0 * (0.5 * (1.0 + cos(3.14159265358979323846 * (double)(ep - 1) / (double)epochs))) + 0.05;

        size_t chunk = (g_num_train + (size_t)threads - 1) / (size_t)threads;
        for (int t = 0; t < threads; t++) {
            ctxs[t].start   = (size_t)t * chunk;
            ctxs[t].end     = ((size_t)(t + 1) * chunk < g_num_train) ? ((size_t)(t + 1) * chunk) : g_num_train;
            ctxs[t].k_scale = k_scale;
            pthread_create(&tids[t], nullptr, grad_worker, &ctxs[t]);
        }

        double total_loss = 0.0;
        double g_mg[TP_TOTAL] = { 0 };
        double g_eg[TP_TOTAL] = { 0 };
        for (int t = 0; t < threads; t++) {
            pthread_join(tids[t], nullptr);
            total_loss += ctxs[t].loss_sum;
            for (int i = 0; i < TP_TOTAL; i++) {
                g_mg[i] += ctxs[t].grad_mg[i];
                g_eg[i] += ctxs[t].grad_eg[i];
            }
        }

        b1t *= beta1;
        b2t *= beta2;
        double inv_n = 1.0 / (double)g_num_train;
        for (int i = 0; i < TP_TOTAL; i++) {
            double gm = g_mg[i] * inv_n;
            double ge = g_eg[i] * inv_n;

            g_m_mg[i] = beta1 * g_m_mg[i] + (1.0 - beta1) * gm;
            g_v_mg[i] = beta2 * g_v_mg[i] + (1.0 - beta2) * gm * gm;
            g_w_mg[i] -= lr * (g_m_mg[i] / (1.0 - b1t)) / (sqrt(g_v_mg[i] / (1.0 - b2t)) + eps);

            g_m_eg[i] = beta1 * g_m_eg[i] + (1.0 - beta1) * ge;
            g_v_eg[i] = beta2 * g_v_eg[i] + (1.0 - beta2) * ge * ge;
            g_w_eg[i] -= lr * (g_m_eg[i] / (1.0 - b1t)) / (sqrt(g_v_eg[i] / (1.0 - b2t)) + eps);
        }
        zero_fixed_slots();

        if (ep == 1 || ep % 50 == 0 || ep == epochs) {
            double val_mse = compute_mse(g_num_train, g_num_pos, k_scale);
            printf("Epoch %3d/%d  lr=%.3f  train=%.6f  val=%.6f\n",
                   ep, epochs, lr, total_loss * inv_n, val_mse);
            fflush(stdout);
        }
    }

    write_eval_params_header(out_path);
    printf("Wrote tuned parameters to %s\n", out_path);

    free(ctxs);
    free(tids);
    free(g_positions);
    free(g_coeffs);
    return 0;
}
