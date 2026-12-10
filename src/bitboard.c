#define _POSIX_C_SOURCE 200809L
#include "bitboard.h"
#include <pthread.h>
#include <string.h>

Magic    ROOK_MAGIC[64];
Magic    BISHOP_MAGIC[64];

Bitboard PAWN_ATT[2][64];
Bitboard KNIGHT_ATT[64];
Bitboard KING_ATT[64];
Bitboard BETWEEN_BB[64][64];
Bitboard LINE_BB[64][64];
Bitboard PASSED_MASK[2][64];
Bitboard OUTPOST_MASK[2][64];
Bitboard FILE_BB[8];
Bitboard RANK_BB[8];
Bitboard ADJ_FILES_BB[8];

static Bitboard g_rook_table[102400];
static Bitboard g_bishop_table[5248];
static pthread_once_t g_bb_once = PTHREAD_ONCE_INIT;

static const uint64_t ROOK_MAGICS[64] = {
    UINT64_C(0x0080001820804000), UINT64_C(0x0040004020001004), UINT64_C(0x0200208042001008), UINT64_C(0x0100081000050021),
    UINT64_C(0x0200042010020008), UINT64_C(0x120002002C181045), UINT64_C(0x0400280120921004), UINT64_C(0x00800D0003402080),
    UINT64_C(0x0020801080204002), UINT64_C(0x1001002040011081), UINT64_C(0x8213004020001304), UINT64_C(0x0082000A00421022),
    UINT64_C(0xC145000500080010), UINT64_C(0x0E96001084020008), UINT64_C(0x0001010001040200), UINT64_C(0x2060802840800900),
    UINT64_C(0x0C2081800020400C), UINT64_C(0x3000404000201000), UINT64_C(0x8002020020804012), UINT64_C(0x0410018008001080),
    UINT64_C(0x0288808008000401), UINT64_C(0x0001010004000802), UINT64_C(0x0086040010018802), UINT64_C(0x0A00020000A40AC5),
    UINT64_C(0x0080004440002000), UINT64_C(0x8800200040005008), UINT64_C(0x21A0080040401000), UINT64_C(0x0000090100100020),
    UINT64_C(0x0000080100110004), UINT64_C(0x0001000300080400), UINT64_C(0x2080500400186B22), UINT64_C(0x1020304200008401),
    UINT64_C(0x0200400024800089), UINT64_C(0x4020402002401009), UINT64_C(0x0000802004801004), UINT64_C(0x0030008008080100),
    UINT64_C(0x1002002012000904), UINT64_C(0x0090800400800200), UINT64_C(0x0014021004000108), UINT64_C(0x8000244882000104),
    UINT64_C(0x0002824000228000), UINT64_C(0x0100201000404001), UINT64_C(0x0181004020010010), UINT64_C(0x0060100061030008),
    UINT64_C(0x0000080011010004), UINT64_C(0x1080020004008080), UINT64_C(0x1000010208040010), UINT64_C(0x2040041142860021),
    UINT64_C(0x0880004000200040), UINT64_C(0x140300E8820C4600), UINT64_C(0x1081007E40200100), UINT64_C(0x0100801000080080),
    UINT64_C(0x1408008008040080), UINT64_C(0x2240040080020080), UINT64_C(0x2800880142100400), UINT64_C(0x160210508D040200),
    UINT64_C(0x8000120484204102), UINT64_C(0xD422030082281042), UINT64_C(0x0005108009204202), UINT64_C(0x2008081000042101),
    UINT64_C(0x0002000850218402), UINT64_C(0x0011000802040001), UINT64_C(0x2108009058020104), UINT64_C(0x0001010406482282),
};

static const uint64_t BISHOP_MAGICS[64] = {
    UINT64_C(0x5404208200410100), UINT64_C(0x0020020208411900), UINT64_C(0x452109040A801000), UINT64_C(0x0004240180008103),
    UINT64_C(0x0404050442008089), UINT64_C(0x0428441004014804), UINT64_C(0x01030C0212420080), UINT64_C(0x0001804050104811),
    UINT64_C(0x0000420202240500), UINT64_C(0x2000A02210860090), UINT64_C(0x0800440434004010), UINT64_C(0x2008024081000238),
    UINT64_C(0x0021640420880020), UINT64_C(0x0001220250046120), UINT64_C(0x8880058804132021), UINT64_C(0x4420008618010C90),
    UINT64_C(0x02200006204C2110), UINT64_C(0x0011020810208492), UINT64_C(0x0008000108010016), UINT64_C(0x02E4001844006A00),
    UINT64_C(0x8040808400E00008), UINT64_C(0x40C4101202020108), UINT64_C(0x0236003108310400), UINT64_C(0x1400480424122800),
    UINT64_C(0x2D88880820200128), UINT64_C(0x0802020810100210), UINT64_C(0x0042240020810400), UINT64_C(0x0040040002110010),
    UINT64_C(0x8200840030802000), UINT64_C(0x4090010241808880), UINT64_C(0x020803A021048843), UINT64_C(0x00021200008C4502),
    UINT64_C(0x0084210811241082), UINT64_C(0x00208A3120600400), UINT64_C(0x0406482200100408), UINT64_C(0x0100020080980080),
    UINT64_C(0x1910120080C49004), UINT64_C(0x0820008900148044), UINT64_C(0x0021010C08011404), UINT64_C(0x20608A0480284C14),
    UINT64_C(0x008088143080401F), UINT64_C(0x00222090041A0840), UINT64_C(0x0002424020801000), UINT64_C(0x8000002019014800),
    UINT64_C(0x0400040094000200), UINT64_C(0x200802004A001410), UINT64_C(0x00200400821A00A0), UINT64_C(0x0402080052801300),
    UINT64_C(0x0006091120100204), UINT64_C(0x0000220802080000), UINT64_C(0x0178804404048003), UINT64_C(0x0040084084040000),
    UINT64_C(0x0820C01020220858), UINT64_C(0x080C090828082422), UINT64_C(0x0020A00421304004), UINT64_C(0x04103410C4004402),
    UINT64_C(0x28A1C04404201208), UINT64_C(0x0080042404040480), UINT64_C(0x0000019954040430), UINT64_C(0x000C81A000840420),
    UINT64_C(0x0008020822C55400), UINT64_C(0x0808280820188082), UINT64_C(0x0C02092004040042), UINT64_C(0x0040140404022821),
};

static Bitboard rook_mask_calc(int sq) {
    int r = sq >> 3, f = sq & 7;
    Bitboard m = 0;
    for (int rr = r + 1; rr <= 6; rr++) m |= sq_bb(rr * 8 + f);
    for (int rr = r - 1; rr >= 1; rr--) m |= sq_bb(rr * 8 + f);
    for (int ff = f + 1; ff <= 6; ff++) m |= sq_bb(r * 8 + ff);
    for (int ff = f - 1; ff >= 1; ff--) m |= sq_bb(r * 8 + ff);
    return m;
}

static Bitboard bishop_mask_calc(int sq) {
    int r = sq >> 3, f = sq & 7;
    Bitboard m = 0;
    static const int8_t dr[4] = { 1,  1, -1, -1 };
    static const int8_t df[4] = { 1, -1,  1, -1 };
    for (int d = 0; d < 4; d++) {
        int rr = r + dr[d], ff = f + df[d];
        while (rr >= 1 && rr <= 6 && ff >= 1 && ff <= 6) {
            m |= sq_bb(rr * 8 + ff);
            rr += dr[d];
            ff += df[d];
        }
    }
    return m;
}

static Bitboard sliding_att_slow(int sq, Bitboard occ, bool is_bishop) {
    int r = sq >> 3, f = sq & 7;
    Bitboard att = 0;
    static const int8_t r_dr[4] = { 1, -1, 0,  0 };
    static const int8_t r_df[4] = { 0,  0, 1, -1 };
    static const int8_t b_dr[4] = { 1,  1, -1, -1 };
    static const int8_t b_df[4] = { 1, -1,  1, -1 };
    const int8_t *dr = is_bishop ? b_dr : r_dr;
    const int8_t *df = is_bishop ? b_df : r_df;

    for (int d = 0; d < 4; d++) {
        int rr = r + dr[d], ff = f + df[d];
        while (rr >= 0 && rr <= 7 && ff >= 0 && ff <= 7) {
            Bitboard b = sq_bb(rr * 8 + ff);
            att |= b;
            if (occ & b) break;
            rr += dr[d];
            ff += df[d];
        }
    }
    return att;
}

static void init_bitboards_once(void) {
    /* 1. Files, Ranks, Adjacent Files */
    for (int i = 0; i < 8; i++) {
        FILE_BB[i] = UINT64_C(0x0101010101010101) << i;
        RANK_BB[i] = UINT64_C(0xFF) << (i * 8);
    }
    for (int f = 0; f < 8; f++) {
        ADJ_FILES_BB[f] = ((f > 0) ? FILE_BB[f - 1] : 0) | ((f < 7) ? FILE_BB[f + 1] : 0);
    }

    /* 2. Pawn, Knight, King attacks & Passed/Outpost masks */
    static const int8_t k_dr[8] = { -1, -1, -1,  0, 0,  1, 1, 1 };
    static const int8_t k_df[8] = { -1,  0,  1, -1, 1, -1, 0, 1 };
    static const int8_t n_dr[8] = { -2, -2, -1, -1,  1,  1,  2, 2 };
    static const int8_t n_df[8] = { -1,  1, -2,  2, -2,  2, -1, 1 };

    for (int sq = 0; sq < 64; sq++) {
        int r = sq >> 3, f = sq & 7;

        Bitboard wpa = 0, bpa = 0;
        if (r < 7) {
            if (f > 0) wpa |= sq_bb((r + 1) * 8 + (f - 1));
            if (f < 7) wpa |= sq_bb((r + 1) * 8 + (f + 1));
        }
        if (r > 0) {
            if (f > 0) bpa |= sq_bb((r - 1) * 8 + (f - 1));
            if (f < 7) bpa |= sq_bb((r - 1) * 8 + (f + 1));
        }
        PAWN_ATT[0][sq] = wpa;
        PAWN_ATT[1][sq] = bpa;

        Bitboard na = 0, ka = 0;
        for (int d = 0; d < 8; d++) {
            int nr = r + n_dr[d], nf = f + n_df[d];
            if (nr >= 0 && nr <= 7 && nf >= 0 && nf <= 7) na |= sq_bb(nr * 8 + nf);
            int kr = r + k_dr[d], kf = f + k_df[d];
            if (kr >= 0 && kr <= 7 && kf >= 0 && kf <= 7) ka |= sq_bb(kr * 8 + kf);
        }
        KNIGHT_ATT[sq] = na;
        KING_ATT[sq]   = ka;

        Bitboard w_ahead = 0, b_ahead = 0;
        for (int rr = r + 1; rr <= 7; rr++) w_ahead |= RANK_BB[rr];
        for (int rr = r - 1; rr >= 0; rr--) b_ahead |= RANK_BB[rr];

        Bitboard triple_file = FILE_BB[f] | ADJ_FILES_BB[f];
        PASSED_MASK[0][sq]  = w_ahead & triple_file;
        PASSED_MASK[1][sq]  = b_ahead & triple_file;
        OUTPOST_MASK[0][sq] = w_ahead & ADJ_FILES_BB[f];
        OUTPOST_MASK[1][sq] = b_ahead & ADJ_FILES_BB[f];
    }

    /* 3. Magic Bitboard Attack Tables (Rook 800 KB + Bishop 41 KB) */
    Bitboard *r_ptr = g_rook_table;
    Bitboard *b_ptr = g_bishop_table;
    for (int sq = 0; sq < 64; sq++) {
        Bitboard rm = rook_mask_calc(sq);
        int rbits = bb_popcount(rm);
        ROOK_MAGIC[sq].mask    = rm;
        ROOK_MAGIC[sq].magic   = ROOK_MAGICS[sq];
        ROOK_MAGIC[sq].shift   = (unsigned)(64 - rbits);
        ROOK_MAGIC[sq].attacks = r_ptr;

        Bitboard sub = 0;
        do {
            size_t idx = (size_t)(((sub * ROOK_MAGICS[sq]) >> ROOK_MAGIC[sq].shift));
            r_ptr[idx] = sliding_att_slow(sq, sub, false);
            sub = (sub - rm) & rm;
        } while (sub != 0);
        r_ptr += (UINT64_C(1) << rbits);

        Bitboard bm = bishop_mask_calc(sq);
        int bbits = bb_popcount(bm);
        BISHOP_MAGIC[sq].mask    = bm;
        BISHOP_MAGIC[sq].magic   = BISHOP_MAGICS[sq];
        BISHOP_MAGIC[sq].shift   = (unsigned)(64 - bbits);
        BISHOP_MAGIC[sq].attacks = b_ptr;

        sub = 0;
        do {
            size_t idx = (size_t)(((sub * BISHOP_MAGICS[sq]) >> BISHOP_MAGIC[sq].shift));
            b_ptr[idx] = sliding_att_slow(sq, sub, true);
            sub = (sub - bm) & bm;
        } while (sub != 0);
        b_ptr += (UINT64_C(1) << bbits);
    }

    /* 4. Between & Line Bitboards (for fast pin/check legality) */
    for (int s1 = 0; s1 < 64; s1++) {
        Bitboard r1 = rook_attacks(s1, 0);
        Bitboard b1 = bishop_attacks(s1, 0);
        for (int s2 = 0; s2 < 64; s2++) {
            BETWEEN_BB[s1][s2] = 0;
            LINE_BB[s1][s2]    = 0;
            if (s1 == s2) continue;
            if (r1 & sq_bb(s2)) {
                LINE_BB[s1][s2]    = (r1 & rook_attacks(s2, 0)) | sq_bb(s1) | sq_bb(s2);
                BETWEEN_BB[s1][s2] = rook_attacks(s1, sq_bb(s2)) & rook_attacks(s2, sq_bb(s1));
            } else if (b1 & sq_bb(s2)) {
                LINE_BB[s1][s2]    = (b1 & bishop_attacks(s2, 0)) | sq_bb(s1) | sq_bb(s2);
                BETWEEN_BB[s1][s2] = bishop_attacks(s1, sq_bb(s2)) & bishop_attacks(s2, sq_bb(s1));
            }
        }
    }
}

void bitboard_init(void) {
    pthread_once(&g_bb_once, init_bitboards_once);
}
