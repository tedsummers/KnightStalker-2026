#ifndef KNIGHTSTALKER_H
#define KNIGHTSTALKER_H

#ifndef KS_VERSION
#define KS_VERSION "2026.11"
#endif
#define KS_ENGINE_NAME "KnightStalker " KS_VERSION

#define KS_UCI_ELO_MIN     1000
#define KS_UCI_ELO_MAX     3050
#define KS_UCI_ELO_DEFAULT 1500

#include "bitboard.h"
#include "endgame.h"
#include "felicity.h"
#include "syzygy.h"
#include "tables.h"
#include "tt.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * KnightStalker 2026 — Pure 64-Square Bitboard ISO C23 Chess Engine
 *
 * Non-emulated ISO C23 chess engine (64-bit Linux, 32-bit Linux, Android OEX):
 *   - Pure 64-square Plain Magic Bitboards
 *   - Lockless 4-way cache-line Zobrist Transposition Table (16-bit packed Move)
 *   - Lazy SMP multi-threading (1..64 threads)
 *   - 128-ply PVS + LMR + Singular Extensions/Multi-Cut + ProbCut + Adaptive NMP +
 *     RFP/FP/LMP/IIR/Razoring + Bitboard X-Ray SEE + 2-ply Follow-up Continuation History
 *   - Pure Bitboard Tapered PeSTO Evaluation + 4096-entry Pawn Hash Table
 *   - Built-in 24 KB Exact KPK Retrograde Bitbase + KBNK/KBPK/KQKP Recognizers
 *   - Native 3-7 Piece Syzygy WDL + DTZ Probing (Fathom) + Embedded Opening Book
 */

enum Color : uint8_t {
    WHITE = 0,
    BLACK = 1,
};

enum PieceType : uint8_t {
    PT_PAWN   = 0,
    PT_KNIGHT = 1,
    PT_BISHOP = 2,
    PT_ROOK   = 3,
    PT_QUEEN  = 4,
    PT_KING   = 5,
    PT_NONE   = 6,
};

/* Piece encoding: 0 = empty; White = 1..6; Black = 9..14 (color bit = 8) */
enum Piece : uint8_t {
    NO_PIECE = 0,
    WP = 1, WN = 2, WB = 3, WR = 4, WQ = 5, WK = 6,
    BP = 9, BN = 10, BB = 11, BR = 12, BQ = 13, BK = 14,
};

[[nodiscard]] static inline uint8_t make_piece(uint8_t color, uint8_t pt) {
    return (uint8_t)((color << 3) | (pt + 1u));
}

[[nodiscard]] static inline uint8_t pc_color(uint8_t pc) {
    return (uint8_t)(pc >> 3);
}

[[nodiscard]] static inline uint8_t pc_type(uint8_t pc) {
    return (uint8_t)((pc & 7u) - 1u);
}

/* Castling right bits */
enum CastleRight : uint8_t {
    CR_WK  = 1,
    CR_WQ  = 2,
    CR_BK  = 4,
    CR_BQ  = 8,
    CR_ALL = 15,
};

/* Standard 0..63 squares (A1=0 .. H8=63) */
enum Square : uint8_t {
    SQ_A1 =  0, SQ_B1 =  1, SQ_C1 =  2, SQ_D1 =  3, SQ_E1 =  4, SQ_F1 =  5, SQ_G1 =  6, SQ_H1 =  7,
    SQ_A2 =  8, SQ_B2 =  9, SQ_C2 = 10, SQ_D2 = 11, SQ_E2 = 12, SQ_F2 = 13, SQ_G2 = 14, SQ_H2 = 15,
    SQ_A3 = 16, SQ_B3 = 17, SQ_C3 = 18, SQ_D3 = 19, SQ_E3 = 20, SQ_F3 = 21, SQ_G3 = 22, SQ_H3 = 23,
    SQ_A4 = 24, SQ_B4 = 25, SQ_C4 = 26, SQ_D4 = 27, SQ_E4 = 28, SQ_F4 = 29, SQ_G4 = 30, SQ_H4 = 31,
    SQ_A5 = 32, SQ_B5 = 33, SQ_C5 = 34, SQ_D5 = 35, SQ_E5 = 36, SQ_F5 = 37, SQ_G5 = 38, SQ_H5 = 39,
    SQ_A6 = 40, SQ_B6 = 41, SQ_C6 = 42, SQ_D6 = 43, SQ_E6 = 44, SQ_F6 = 45, SQ_G6 = 46, SQ_H6 = 47,
    SQ_A7 = 48, SQ_B7 = 49, SQ_C7 = 50, SQ_D7 = 51, SQ_E7 = 52, SQ_F7 = 53, SQ_G7 = 54, SQ_H7 = 55,
    SQ_A8 = 56, SQ_B8 = 57, SQ_C8 = 58, SQ_D8 = 59, SQ_E8 = 60, SQ_F8 = 61, SQ_G8 = 62, SQ_H8 = 63,
    SQ_NONE = 64,
};

[[nodiscard]] static inline int sq_make(int rank, int file) { return (rank << 3) | file; }
[[nodiscard]] static inline int sq_rank(int sq) { return sq >> 3; }
[[nodiscard]] static inline int sq_file(int sq) { return sq & 7; }

/* Packed 16-bit Move: from(0..5) | to(6..11) | flags(12..15) */
typedef uint16_t Move;
constexpr Move MOVE_NONE = 0;

enum MoveFlag : uint8_t {
    MF_QUIET        = 0,
    MF_DOUBLE_PUSH  = 1,
    MF_CASTLE_K     = 2,
    MF_CASTLE_Q     = 3,
    MF_CAP          = 4,
    MF_EP           = 5,
    MF_PROMO_N      = 8,
    MF_PROMO_B      = 9,
    MF_PROMO_R      = 10,
    MF_PROMO_Q      = 11,
    MF_PROMO_CAP_N  = 12,
    MF_PROMO_CAP_B  = 13,
    MF_PROMO_CAP_R  = 14,
    MF_PROMO_CAP_Q  = 15,
};

[[nodiscard]] static inline Move make_move(int from, int to, uint8_t flags) {
    return (Move)((uint16_t)from | ((uint16_t)to << 6) | ((uint16_t)flags << 12));
}
[[nodiscard]] static inline int     move_from(Move m)        { return m & 0x3Fu; }
[[nodiscard]] static inline int     move_to(Move m)          { return (m >> 6) & 0x3Fu; }
[[nodiscard]] static inline uint8_t move_flags(Move m)       { return (uint8_t)(m >> 12); }
[[nodiscard]] static inline bool    move_is_cap(Move m)      { return (m & (4u << 12)) != 0; }
[[nodiscard]] static inline bool    move_is_promo(Move m)    { return (m & (8u << 12)) != 0; }
[[nodiscard]] static inline bool    move_is_tactical(Move m) { return (m & (12u << 12)) != 0; }
[[nodiscard]] static inline bool    move_is_ep(Move m)       { return move_flags(m) == MF_EP; }
[[nodiscard]] static inline bool    move_is_castle(Move m)   { uint8_t f = move_flags(m); return f == MF_CASTLE_K || f == MF_CASTLE_Q; }
[[nodiscard]] static inline uint8_t move_promo_pt(Move m)    { return (uint8_t)((move_flags(m) & 3u) + PT_KNIGHT); }

/* Score constants (centipawns) */
constexpr int16_t SCORE_INF         = 32000;
constexpr int16_t SCORE_MATE        = 31000;
constexpr int16_t SCORE_MATE_IN_MAX = 30700;
constexpr int16_t SCORE_NONE        = -32001;

/* Capacities */
constexpr int MAX_PLY        = 128;
constexpr int PLY_BASE       = 2;
constexpr int PLY_STACK_SIZE = MAX_PLY + PLY_BASE + 6;
constexpr int MAX_MOVES      = 256;
constexpr int MAX_GAME_HIST  = 2048;
constexpr int PAWN_HASH_SIZE = 4096;
constexpr int PAWN_HASH_MASK = PAWN_HASH_SIZE - 1;
constexpr int CORR_HIST_SIZE = 16384;
constexpr int CORR_HIST_MASK = CORR_HIST_SIZE - 1;
constexpr int NP_CORR_SIZE   = 8192;
constexpr int NP_CORR_MASK   = NP_CORR_SIZE - 1;
constexpr int MAX_THREADS    = 64;
constexpr int MOVE_POOL_SIZE = 2 * MAX_PLY * MAX_MOVES + 512;

typedef struct {
    uint64_t key;
    Bitboard passed_bb[2];
    int16_t  mg;
    int16_t  eg;
    uint8_t  pad[4];
} PawnHashEntry;

typedef struct {
    uint64_t hash;
    uint64_t pawn_hash;
    uint64_t nonpawn_hash[2];
    int      halfmove;
    uint8_t  castling;
    uint8_t  ep_sq;         /* 0..63 or SQ_NONE (64) */
    uint8_t  captured_pc;   /* NO_PIECE if quiet */
    uint8_t  moved_pc;      /* Piece moved at this ply */
    Move     cur_move;
    Move     excluded_move;
    Move     killer1;
    Move     killer2;
    int16_t  static_eval;
} PlyState;

typedef struct {
    Move     mv;
    uint64_t hash;
    int      halfmove;
    uint8_t  castling;
    uint8_t  ep_sq;
    uint8_t  captured_pc;
} GameHistEntry;

typedef struct Engine {
    /* Pure 64-square Bitboards (hot cache line) */
    alignas(64) Bitboard bb[2][6];
    Bitboard occ[2];
    Bitboard occ_all;
    uint8_t  board[64];        /* Direct 0..63 piece lookup (1 cache line!) */

    uint8_t  stm;
    uint8_t  king_sq[2];
    uint8_t  castling;         /* 4-bit castling rights (CR_WK..CR_BQ) */
    uint8_t  ep_sq;            /* En passant target square (0..63) or SQ_NONE (64) */
    uint64_t hash;
    uint64_t pawn_hash;
    uint64_t nonpawn_hash[2];
    int      halfmove_clock;
    int      non_pawn_mat[2];
    int      phase;            /* 0..24 tapered phase (N=1, B=1, R=2, Q=4) */
    bool     from_startpos;
    bool     book_enabled;

    /* Game history for O(1) Zobrist repetition & book probing */
    GameHistEntry game_hist[MAX_GAME_HIST];
    int      game_ply;

    /* Search stack & flat move/score pools */
    PlyState stack[PLY_STACK_SIZE];
    Move     move_pool[MOVE_POOL_SIZE];
    int32_t  score_pool[MOVE_POOL_SIZE];

    /* Heuristics & tables (per-thread) */
    Move     countermove[64][64];     /* [prev_from][prev_to] */
    int16_t  butterfly[2][64][64];    /* [stm][from][to] */
    int16_t  cap_hist[16][64][6];     /* [moved_pc][to][victim_pt] */
    int16_t  cont_hist[16][64][64];   /* 1-ply continuation [prev_pc][prev_to][to] */
    int16_t  follow_hist[16][64][64]; /* 2-ply follow-up [prev2_pc][prev2_to][to] */
    int16_t  pawn_corr[2][CORR_HIST_SIZE];     /* Pawn-structure eval correction history */
    int16_t  nonpawn_corr[2][2][NP_CORR_SIZE]; /* Non-pawn piece eval correction [stm][color][hash] */
    int16_t  cont_corr[2][16][64];             /* 1-ply continuation eval correction [stm][prev_pc][prev_to] */
    int16_t  follow_corr[2][16][64];           /* 2-ply follow-up eval correction [stm][prev2_pc][prev2_to] */
    PawnHashEntry pawn_tt[PAWN_HASH_SIZE];

    /* Triangular PV table (full 128-ply depth with exact Move flags) */
    Move     pv_table[MAX_PLY + 1][MAX_PLY + 1];
    uint8_t  pv_len[MAX_PLY + 1];
    Move     root_pv[MAX_PLY + 1];
    int      root_pv_len;

    /* Root move list & per-move node counters for smart time management */
    Move     root_moves[MAX_MOVES];
    uint64_t root_move_nodes[MAX_MOVES];
    int      root_move_count;
    int16_t  best_score;

    /* Shared TT & Lazy SMP coordination */
    TranspositionTable *tt;
    int      thread_id;
    int      num_threads;

    /* Search control & statistics */
    uint64_t nodes;
    uint64_t tb_hits;
    int      time_cnt;
    int      max_depth;
    int      cur_depth;
    int      seldepth;
    int64_t  start_time_ms;
    int64_t  time_start_ms;    /* Reset on ponderhit for time-limit tracking */
    int64_t  soft_limit_ms;
    int64_t  hard_limit_ms;
    uint64_t node_limit;
    bool     time_limited;
    bool     fixed_movetime;
    bool     pondering;
    bool     silent;
    bool     abort_search;
    _Atomic bool *external_stop;
    _Atomic bool *smp_stop;
    _Atomic bool *ponderhit_flag;
    _Atomic uint64_t *shared_nodes;
    _Atomic uint64_t *shared_tb_hits;

    /* UCI options */
    bool     opt_own_book;
    bool     opt_gambit_mode;
    bool     opt_speculative_mode;
    bool     opt_limit_strength;
    int      opt_uci_elo;
    bool     opt_ponder;
    int      opt_hash_mb;
    int      opt_threads;
    int      opt_move_overhead;
    bool     opt_use_syzygy;
    int      opt_syzygy_probe_depth;
    int      opt_syzygy_probe_limit;
    bool     opt_syzygy_50_move_rule;
    bool     opt_use_felicity;
    bool     opt_felicity_root_probe;
} Engine;

extern const int16_t SEE_PIECE_VAL[7];

/* ---- board.c ---- */
void     board_clear(Engine *e);
void     board_init_startpos(Engine *e);
bool     board_set_fen(Engine *e, const char *fen);
void     board_to_fen(const Engine *e, char *buf, size_t cap);
void     board_recompute_state(Engine *e);
Bitboard attackers_to(const Engine *e, int sq, Bitboard occ);
bool     is_square_attacked(const Engine *e, int sq, uint8_t attacker_color);
Bitboard pinned_pieces(const Engine *e, uint8_t color);
bool     is_move_legal(const Engine *e, Move mv, Bitboard pinned);
bool     gives_check(const Engine *e, Move mv);
int      see_exact(const Engine *e, Move mv);
bool     see_ge(const Engine *e, Move mv, int threshold);
void     do_move(Engine *e, int ply, Move mv);
void     undo_move(Engine *e, int ply, Move mv);
void     do_null_move(Engine *e, int ply);
void     undo_null_move(Engine *e, int ply);
bool     play_user_move(Engine *e, Move mv);
bool     is_repetition(const Engine *e, int ply);
bool     is_insufficient_material(const Engine *e);

/* ---- movegen.c ---- */
int      gen_captures(const Engine *e, Move *out);
int      gen_quiets(const Engine *e, Move *out);
int      gen_legal_moves(const Engine *e, Move *out);
bool     is_move_pseudo_legal(const Engine *e, Move mv);

/* ---- eval.c ---- */
int16_t  eval_position(Engine *e);

/* ---- search.c ---- */
void     search_clear_all(Engine *e);
Move     search_best_move(Engine *e);
Move     search_mate(Engine *e, int max_mate_moves);
int64_t  now_ms(void);
void     move_to_uci(Move m, char out[8]);
bool     parse_uci_move(const Engine *e, const char *str, Move *out_move);

/* ---- book.c ---- */
bool     book_probe(Engine *e, Move *out_move);

/* ---- uci.c ---- */
void     uci_loop(void);
void     uci_report_pv(const Engine *e, int depth, int16_t score, uint64_t total_nodes,
                       uint64_t total_tbhits, int hashfull);

#endif /* KNIGHTSTALKER_H */
