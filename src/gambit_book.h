#ifndef KS_GAMBIT_BOOK_H
#define KS_GAMBIT_BOOK_H

#include <stdint.h>

/* Curated Gambit Book: 50 lines from GambitSuite2008 + 22 classic gambit additions
 * = 72 total White & Black gambit lines (weights empirically tuned over 6,000 games) */

typedef struct {
    uint8_t side;
    uint8_t weight;
    uint8_t len;
    uint8_t from[32];
    uint8_t to[32];
} GambitLine;

static const GambitLine GAMBIT_LINES[] = {
    /* Classic additions (Vienna, Cochrane, Queen's, Elephant, Stafford) */
    { WHITE, 20, 5, { SQ_E2, SQ_E7, SQ_B1, SQ_G8, SQ_F2 }, { SQ_E4, SQ_E5, SQ_C3, SQ_F6, SQ_F4 } }, /* Vienna Gambit */
    { WHITE, 24, 9, { SQ_E2, SQ_E7, SQ_G1, SQ_G8, SQ_F3, SQ_D7, SQ_E5, SQ_E8, SQ_D2 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_F6, SQ_E5, SQ_D6, SQ_F7, SQ_F7, SQ_D4 } }, /* Cochrane Gambit */
    { WHITE, 14, 3, { SQ_D2, SQ_D7, SQ_C2 }, { SQ_D4, SQ_D5, SQ_C4 } }, /* Queen's Gambit */
    { BLACK,  1, 4, { SQ_E2, SQ_E7, SQ_G1, SQ_D7 }, { SQ_E4, SQ_E5, SQ_F3, SQ_D5 } }, /* Elephant Gambit */
    { BLACK,  4, 8, { SQ_E2, SQ_E7, SQ_G1, SQ_G8, SQ_F3, SQ_B8, SQ_E5, SQ_D7 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_F6, SQ_E5, SQ_C6, SQ_C6, SQ_C6 } }, /* Stafford Gambit */

    /* GambitSuite2008 (50 classic gambit lines) */
    { WHITE,  1, 12, { 12, 50, 11, 34, 10, 27, 1, 57, 6, 52, 5, 48 }, { 28, 34, 27, 27, 18, 18, 18, 42, 21, 44, 26, 40 } }, /* 1. Sicilian Morra gambit 1 */
    { WHITE,  1, 20, { 12, 50, 11, 34, 10, 27, 1, 57, 6, 52, 5, 51, 4, 61, 3, 62, 5, 44, 2, 60 }, { 28, 34, 27, 27, 18, 18, 18, 42, 21, 44, 26, 43, 6, 52, 12, 45, 3, 36, 20, 62 } }, /* 2. Sicilian Morra gambit 2 */
    { WHITE,  4, 5, { 12, 50, 8, 52, 9 }, { 28, 34, 16, 44, 25 } }, /* 3. Sicilian Wing gambit 1 */
    { WHITE, 16, 9, { 12, 50, 9, 34, 8, 51, 28, 59, 6 }, { 28, 34, 25, 25, 16, 35, 35, 35, 21 } }, /* 4. Sicilian Wing gambit 2 */
    { WHITE, 20, 9, { 12, 52, 6, 51, 28, 50, 9, 34, 8 }, { 28, 44, 21, 35, 36, 34, 25, 25, 16 } }, /* 5. French Wing gambit */
    { WHITE, 18, 22, { 12, 52, 11, 51, 1, 62, 28, 45, 5, 50, 10, 57, 6, 34, 18, 59, 4, 42, 21, 41, 11, 27 }, { 28, 44, 27, 35, 11, 45, 36, 51, 19, 34, 18, 42, 21, 27, 27, 41, 6, 27, 27, 27, 21, 41 } }, /* 6. French Tarrasch gambit */
    { BLACK,  1, 6, { 12, 51, 28, 62, 11, 58 }, { 28, 35, 35, 45, 27, 30 } }, /* 7. Scandinavian gambit */
    { WHITE, 12, 15, { 12, 52, 13, 36, 6, 54, 15, 38, 21, 62, 5, 51, 28, 61, 11 }, { 28, 36, 29, 29, 21, 38, 31, 30, 36, 45, 26, 35, 35, 43, 27 } }, /* 8. King's gambit 1 */
    { WHITE, 12, 12, { 12, 52, 13, 36, 6, 54, 15, 38, 21, 51, 36, 62 }, { 28, 36, 29, 29, 21, 38, 31, 30, 36, 43, 30, 45 } }, /* 9. King's gambit 2 */
    { WHITE, 12, 8, { 12, 52, 13, 36, 6, 54, 5, 61 }, { 28, 36, 29, 29, 21, 38, 26, 54 } }, /* 10. King's gambit 3 */
    { WHITE,  1, 11, { 12, 52, 13, 36, 6, 51, 28, 62, 5, 45, 4 }, { 28, 36, 29, 29, 21, 35, 35, 45, 26, 35, 6 } }, /* 11. King's gambit 4 */
    { WHITE,  4, 11, { 12, 52, 13, 36, 6, 51, 11, 54, 15, 38, 21 }, { 28, 36, 29, 29, 21, 43, 27, 38, 31, 30, 6 } }, /* 12. King's gambit 5 */
    { WHITE,  1, 14, { 12, 52, 13, 36, 5, 62, 1, 50, 26, 51, 28, 42, 11, 61 }, { 28, 36, 29, 29, 26, 45, 18, 42, 17, 35, 35, 35, 27, 43 } }, /* 13. King's gambit 6 */
    { WHITE,  4, 7, { 12, 52, 13, 36, 5, 59, 4 }, { 28, 36, 29, 29, 26, 31, 5 } }, /* 14. King's gambit 7 */
    { WHITE,  1, 13, { 12, 52, 5, 62, 11, 36, 6, 45, 3, 28, 2, 61, 1 }, { 28, 36, 26, 45, 27, 27, 21, 28, 27, 45, 38, 52, 18 } }, /* 15. Urusov gambit */
    { BLACK,  1, 20, { 12, 52, 1, 62, 5, 45, 3, 28, 26, 57, 18, 54, 39, 53, 21, 59, 33, 60, 50, 49 }, { 28, 36, 18, 45, 26, 28, 39, 43, 17, 42, 33, 46, 21, 37, 35, 52, 50, 59, 56, 41 } }, /* 16. Frankenstein gambit */
    { WHITE, 20, 9, { 12, 52, 11, 36, 10, 27, 5, 18, 2 }, { 28, 36, 27, 27, 18, 18, 26, 9, 9 } }, /* 17. Danish gambit */
    { BLACK,  1, 6, { 12, 52, 6, 53, 21, 59 }, { 28, 36, 21, 37, 36, 45 } }, /* 18. Latvian gambit 1 */
    { BLACK,  1, 11, { 12, 52, 6, 53, 5, 37, 21, 51, 3, 54, 36 }, { 28, 36, 21, 37, 26, 28, 36, 35, 39, 46, 46 } }, /* 19. Latvian gambit 2 */
    { WHITE, 24, 11, { 12, 52, 6, 57, 11, 36, 10, 27, 1, 61, 5 }, { 28, 36, 21, 42, 27, 27, 18, 18, 18, 25, 26 } }, /* 20. Scotch gambit */
    { WHITE, 20, 28, { 12, 52, 6, 57, 11, 36, 5, 61, 4, 62, 28, 51, 36, 35, 5, 58, 21, 59, 1, 35, 18, 60, 14, 37, 38, 53, 45, 63 }, { 28, 36, 21, 42, 27, 27, 26, 34, 6, 45, 36, 35, 45, 26, 4, 44, 38, 35, 18, 37, 28, 58, 30, 36, 44, 44, 54, 62 } }, /* 21. Two Knight's gambit */
    { WHITE, 14, 9, { 12, 52, 6, 57, 1, 62, 11, 36, 18 }, { 28, 36, 21, 42, 18, 45, 27, 27, 35 } }, /* 22. Belgrade gambit */
    { WHITE, 10, 11, { 12, 52, 6, 57, 5, 61, 9, 34, 10, 25, 11 }, { 28, 36, 21, 42, 26, 34, 25, 25, 18, 32, 27 } }, /* 23. Evans gambit */
    { BLACK, 20, 14, { 12, 52, 6, 57, 5, 62, 21, 51, 28, 49, 26, 42, 10, 45 }, { 28, 36, 21, 42, 26, 45, 38, 35, 35, 33, 5, 27, 18, 35 } }, /* 24. Fritz gambit */
    { BLACK,  1, 18, { 12, 52, 6, 57, 5, 53, 1, 37, 18, 51, 21, 35, 36, 59, 3, 62, 13, 38 }, { 28, 36, 21, 42, 33, 37, 18, 28, 28, 35, 36, 28, 42, 38, 12, 45, 29, 29 } }, /* 25. Ruy Lopez Schliemann */
    { BLACK, 12, 22, { 12, 52, 6, 57, 5, 48, 33, 62, 4, 61, 5, 49, 24, 60, 10, 51, 28, 45, 21, 42, 4, 50 }, { 28, 36, 21, 42, 33, 40, 24, 45, 6, 52, 4, 33, 17, 62, 18, 35, 35, 35, 36, 36, 36, 42 } }, /* 26. Ruy Lopez Marshall gambit */
    { BLACK,  2, 6, { 11, 62, 10, 52, 27, 45 }, { 27, 45, 26, 36, 36, 30 } }, /* 27. Budapest gambit 1 */
    { BLACK,  2, 6, { 11, 62, 10, 52, 27, 45 }, { 27, 45, 26, 36, 36, 28 } }, /* 28. Budapest gambit 2 */
    { BLACK,  2, 12, { 11, 62, 10, 50, 27, 49, 26, 48, 33, 54, 1, 58 }, { 27, 45, 26, 34, 35, 33, 33, 40, 40, 46, 18, 40 } }, /* 29. Benko gambit 1 */
    { BLACK,  2, 19, { 11, 62, 10, 50, 27, 49, 26, 48, 33, 54, 1, 58, 6, 51, 14, 61, 5, 57, 0 }, { 27, 45, 26, 34, 35, 33, 33, 40, 40, 46, 18, 40, 21, 43, 22, 54, 14, 51, 1 } }, /* 30. Benko gambit 2 */
    { BLACK,  1, 8, { 11, 62, 10, 52, 6, 50, 27, 49 }, { 27, 45, 26, 44, 21, 34, 35, 33 } }, /* 31. Blumenfeld gambit 1 */
    { BLACK,  1, 17, { 11, 62, 10, 52, 6, 50, 27, 49, 35, 53, 26, 51, 12, 61, 5, 60, 4 }, { 27, 45, 26, 44, 21, 34, 35, 33, 44, 44, 33, 35, 20, 43, 12, 62, 6 } }, /* 32. Blumenfeld gambit 2 */
    { WHITE,  1, 9, { 11, 51, 12, 35, 1, 62, 13, 28, 6 }, { 27, 35, 28, 28, 18, 45, 21, 21, 21 } }, /* 33. Blackmar Diemer gambit 1 */
    { WHITE,  1, 15, { 11, 51, 12, 35, 1, 62, 13, 28, 6, 54, 5, 61, 4, 60, 3 }, { 27, 35, 28, 28, 18, 45, 21, 21, 21, 46, 26, 54, 6, 62, 4 } }, /* 34. Blackmar Diemer gambit 2 */
    { BLACK, 24, 12, { 11, 51, 10, 52, 27, 35, 6, 57, 14, 62, 5, 52 }, { 27, 35, 26, 36, 36, 27, 21, 42, 22, 52, 14, 46 } }, /* 35. Albin's Counter gambit 1 */
    { BLACK,  1, 14, { 11, 51, 10, 52, 27, 35, 6, 57, 14, 58, 5, 59, 4, 60 }, { 27, 35, 26, 36, 36, 27, 21, 42, 22, 30, 14, 51, 6, 58 } }, /* 36. Albin's Counter gambit 2 */
    { BLACK,  4, 6, { 11, 51, 10, 58, 3, 52 }, { 27, 35, 26, 37, 17, 36 } }, /* 37. QP gambit */
    { WHITE, 24, 14, { 11, 51, 10, 50, 6, 62, 1, 35, 12, 49, 28, 45, 8, 52 }, { 27, 35, 26, 42, 21, 45, 18, 26, 28, 33, 36, 35, 24, 44 } }, /* 38. Slav Geller gambit */
    { WHITE, 20, 16, { 11, 51, 10, 50, 1, 52, 12, 35, 18, 61, 2, 59, 11, 27, 5, 57 }, { 27, 35, 26, 42, 18, 44, 28, 28, 28, 25, 11, 27, 25, 28, 12, 40 } }, /* 39. Slav Modern gambit */
    { WHITE, 24, 21, { 11, 51, 10, 50, 6, 62, 1, 52, 2, 55, 38, 35, 12, 54, 31, 49, 5, 58, 15, 38, 21 }, { 27, 35, 26, 42, 21, 45, 18, 44, 38, 47, 31, 26, 28, 38, 22, 33, 12, 49, 31, 30, 36 } }, /* 40. Slav Moscow gambit */
    { WHITE,  1, 7, { 11, 53, 12, 37, 1, 62, 2 }, { 27, 37, 28, 28, 18, 45, 38 } }, /* 41. Staunton gambit */
    { WHITE,  4, 9, { 11, 53, 1, 51, 12, 35, 2, 62, 13 }, { 27, 37, 18, 35, 28, 28, 29, 45, 21 } }, /* 42. Dutch gambit */
    { WHITE,  1, 8, { 6, 53, 12, 37, 21, 51, 11, 59 }, { 21, 37, 28, 28, 38, 35, 19, 43 } }, /* 43. Dutch Flank gambit */
    { WHITE,  1, 5, { 6, 53, 11, 62, 12 }, { 21, 37, 19, 45, 28 } }, /* 44. Dutch Flank gambit 2 */
    { BLACK,  4, 8, { 13, 52, 29, 51, 36, 61, 6, 54 }, { 29, 36, 36, 43, 43, 43, 21, 38 } }, /* 45. From's gambit 1 */
    { BLACK,  4, 8, { 13, 52, 29, 51, 36, 61, 6, 62 }, { 29, 36, 36, 43, 43, 43, 21, 45 } }, /* 46. From's gambit 2 */
    { WHITE,  1, 5, { 9, 52, 2, 61, 13 }, { 25, 36, 9, 25, 29 } }, /* 47. Sokolski gambit */
    { WHITE,  1, 6, { 14, 51, 5, 58, 10, 50 }, { 30, 35, 14, 30, 26, 42 } }, /* 48. Grob gambit */
    { WHITE,  1, 5, { 11, 53, 14, 37, 15 }, { 27, 37, 30, 30, 23 } }, /* 49. Dutch Wing gambit 1 */
    { WHITE,  1, 7, { 11, 53, 3, 51, 14, 37, 15 }, { 27, 37, 19, 35, 30, 30, 23 } }, /* 50. Dutch Wing gambit 2 */

    /* Expanded classic & gap-filling gambits (51..67) */
    { WHITE,  1, 9, { SQ_E2, SQ_C7, SQ_D2, SQ_D7, SQ_B1, SQ_D5, SQ_F2, SQ_E4, SQ_G1 },
                { SQ_E4, SQ_C6, SQ_D4, SQ_D5, SQ_C3, SQ_E4, SQ_F3, SQ_F3, SQ_F3 } }, /* 51. Caro-Kann Rasa-Studier gambit */
    { WHITE, 24, 5, { SQ_E2, SQ_C7, SQ_D2, SQ_D7, SQ_F2 },
                { SQ_E4, SQ_C6, SQ_D4, SQ_D5, SQ_F3 } }, /* 52. Caro-Kann Fantasy gambit */
    { BLACK, 20, 8, { SQ_C2, SQ_E7, SQ_B1, SQ_G8, SQ_G1, SQ_E5, SQ_F3, SQ_B7 },
                { SQ_C4, SQ_E5, SQ_C3, SQ_F6, SQ_F3, SQ_E4, SQ_G5, SQ_B5 } }, /* 53. Bellon gambit */
    { BLACK, 16, 2, { SQ_C2, SQ_B7 }, { SQ_C4, SQ_B5 } }, /* 54. English Jaenisch gambit */
    { WHITE, 12, 5, { SQ_G1, SQ_D7, SQ_C2, SQ_D5, SQ_E2 },
                { SQ_F3, SQ_D5, SQ_C4, SQ_C4, SQ_E3 } }, /* 55. Reti gambit */
    { WHITE,  4, 3, { SQ_G1, SQ_F7, SQ_E2 }, { SQ_F3, SQ_F5, SQ_E4 } }, /* 56. Lisitsin gambit */
    { WHITE, 18, 9, { SQ_D2, SQ_G8, SQ_C2, SQ_E7, SQ_G2, SQ_D7, SQ_F1, SQ_D5, SQ_G1 },
                { SQ_D4, SQ_F6, SQ_C4, SQ_E6, SQ_G3, SQ_D5, SQ_G2, SQ_C4, SQ_F3 } }, /* 57. Catalan gambit */
    { WHITE,  6, 16, { SQ_E2, SQ_E7, SQ_D2, SQ_D7, SQ_E4, SQ_C7, SQ_C2, SQ_B8, SQ_G1, SQ_D8, SQ_F1, SQ_C5, SQ_C3, SQ_C8, SQ_E1, SQ_C6 },
                { SQ_E4, SQ_E6, SQ_D4, SQ_D5, SQ_E5, SQ_C5, SQ_C3, SQ_C6, SQ_F3, SQ_B6, SQ_D3, SQ_D4, SQ_D4, SQ_D7, SQ_G1, SQ_D4 } }, /* 58. Milner-Barry gambit */
    { WHITE, 24, 7, { SQ_E2, SQ_E7, SQ_G1, SQ_B8, SQ_D2, SQ_E5, SQ_C2 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_C6, SQ_D4, SQ_D4, SQ_C3 } }, /* 59. Goring gambit */
    { BLACK,  1, 8, { SQ_E2, SQ_E7, SQ_G1, SQ_B8, SQ_F1, SQ_G8, SQ_F3, SQ_F8 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_C6, SQ_C4, SQ_F6, SQ_G5, SQ_C5 } }, /* 60. Traxler Counterattack */
    { BLACK,  8, 12, { SQ_D2, SQ_D7, SQ_C2, SQ_C7, SQ_B1, SQ_E7, SQ_E2, SQ_D5, SQ_C3, SQ_F8, SQ_C1, SQ_D8 },
                { SQ_D4, SQ_D5, SQ_C4, SQ_C6, SQ_C3, SQ_E6, SQ_E4, SQ_E4, SQ_E4, SQ_B4, SQ_D2, SQ_D4 } }, /* 61. Semi-Slav Marshall gambit */
    { BLACK,  8, 6, { SQ_E2, SQ_D7, SQ_E4, SQ_G8, SQ_C2, SQ_E7 },
                { SQ_E4, SQ_D5, SQ_D5, SQ_F6, SQ_C4, SQ_E6 } }, /* 62. Icelandic-Palme gambit */
    { WHITE,  4, 9, { SQ_E2, SQ_E7, SQ_F2, SQ_E5, SQ_G1, SQ_G7, SQ_F1, SQ_G5, SQ_E1 },
                { SQ_E4, SQ_E5, SQ_F4, SQ_F4, SQ_F3, SQ_G5, SQ_C4, SQ_G4, SQ_G1 } }, /* 63. Muzio gambit */
    { WHITE, 12, 7, { SQ_E2, SQ_E7, SQ_G1, SQ_B8, SQ_B1, SQ_G8, SQ_F3 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_C6, SQ_C3, SQ_F6, SQ_E5 } }, /* 64. Halloween gambit */
    { BLACK,  1, 6, { SQ_E2, SQ_E7, SQ_G1, SQ_B8, SQ_F1, SQ_F7 },
                { SQ_E4, SQ_E5, SQ_F3, SQ_C6, SQ_C4, SQ_F5 } }, /* 65. Rousseau gambit */
    { BLACK,  1, 2, { SQ_D2, SQ_E7 }, { SQ_D4, SQ_E5 } }, /* 66. Englund gambit */
    { WHITE,  1, 3, { SQ_G1, SQ_D7, SQ_E2 }, { SQ_F3, SQ_D5, SQ_E4 } }, /* 67. Tennison gambit */
};

#endif /* KS_GAMBIT_BOOK_H */
