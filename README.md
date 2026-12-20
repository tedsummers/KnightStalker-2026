<p align="center">
  <img src="assets/knightstalker-logo.png" alt="KnightStalker 2026 Logo" width="480" />
</p>

# KnightStalker 2026

A fast, standalone **pure 64-square magic-bitboard ISO C23 UCI chess engine** for **Linux (64/32-bit)**, **Windows (64/32-bit)**, **macOS (Apple Silicon & Intel)**, and **Android (Open Exchange / OEX APK)**. A modernized version of the original KnightStalker, aka Quest / Fritz 1.0 created by Frans Morsch. This version was made possible due to the use of A.I. (Google Gemini) under the directions of Ted Summers.

---

## Downloads (`v2026.11`)

Pre-built binaries are available on the [Releases](https://github.com/tedsummers/KnightStalker-2026/releases/tag/v2026.11) page:

| Platform | Asset | Architecture | Max Hash | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Linux (64-bit)** | `knightstalker2026-x86_64` | x86-64 ELF | 8192 MB | Dynamically linked (`-O3 -flto`) |
| **Linux (32-bit)** | `knightstalker2026-x86` | i386 ELF | 1024 MB | Dynamically linked (`-O3 -flto`) |
| **Windows (64-bit)** | `knightstalker2026-win64.exe` | x86-64 PE32+ | 8192 MB | Standalone native Win32 threads (zero external DLLs) |
| **Windows (32-bit)** | `knightstalker2026-win32.exe` | i386 PE32 | 1024 MB | Standalone native Win32 threads (zero external DLLs) |
| **macOS (Apple Silicon)** | `knightstalker2026-macos-arm64` | arm64 Mach-O | 8192 MB | M1 / M2 / M3 / M4 |
| **macOS (Intel)** | `knightstalker2026-macos-x86_64` | x86-64 Mach-O | 8192 MB | Intel Macs |
| **Android (OEX APK)** | `knightstalker2026-android-oex.apk` | `arm64-v8a`, `armeabi-v7a`, `x86_64`, `x86` | 8192 / 1024 MB | Signed v1+v2+v3 (`com.knightstalker2026.uci`, Android 5.0–17) |

---

## Features

- **Pure 64-Square Plain Magic Bitboards** (`src/bitboard.c`, `src/board.c`, `src/movegen.c`):
  - 128 verified magic constants (800 KB rook + 41 KB bishop tables, `< 1 ms` startup).
  - Packed 16-bit `Move`, O(1) pinned-piece legality checking (including castling & horizontal/diagonal en-passant pins), zero-magic `LINE_BB`/`BETWEEN_BB` `gives_check`, inline SWAR `bb_popcount` (portable x86-64-v1 with zero `libgcc` calls), and early-exit bitboard X-ray `see_ge` / `see_exact`.
- **Lockless 4-Way Cache-Line Zobrist Transposition Table** (`src/tt.c`):
  - 64-byte aligned buckets using Hyatt lockless XOR (`_Atomic uint64_t`), `tt_prefetch` after move/null-move, mate-ply normalization, `hashfull` reporting, and **up to 8192 MB Hash** on 64-bit (`1024 MB` on 32-bit) with instant demand-zeroed allocation (`VirtualAlloc` on Windows, `calloc` on POSIX) and graceful RAM step-down.
- **Lazy SMP Multi-Threading & Modern Search** (`src/search.c`):
  - `1–64` threads with depth staggering and shared lockless TT.
  - 128-ply search & full triangular PV, Interior PVS, `128×64` `cutnode`-aware logarithmic LMR with post-LMR deeper/shallower re-search, **4-Table Eval Correction History** (pawn-hash + incremental White/Black non-pawn piece hash + 1-ply continuation + 2-ply follow-up correction), **Singular & Double Extensions + Multi-Cut** (`ply < 2 * root_depth`), passed-pawn 7th-rank push extensions, **ProbCut**, uncapped **Adaptive Null-Move Pruning** with endgame zugzwang verification (`depth >= 12`), TT-refined Reverse Futility Pruning, Razoring, IIR, check-safe LMP / Futility / SEE / History Leaf Pruning, gradual aspiration windows, and **Staged Move Generation** (`TT -> Good Captures -> 2 Killers -> Countermove -> Quiets -> Bad Captures`, skipping quiet movegen & history scoring on ~85% of cut-nodes).
  - Full FIDE draw rules (O(1) Zobrist repetition, 50-move rule, insufficient material), underpromotions, exact forced-mate solver (`go mate N`), node-fraction game-clock time management, `Move Overhead`, `Ponder`/`ponderhit`, and safe handling of zero/negative clocks.
- **Texel-Tuned Bitboard Evaluation & Endgame Knowledge** (`src/eval.c`, `src/eval_params.h`, `src/endgame.c`, `src/syzygy.c`, `src/felicity_bridge.cpp`):
  - **~1,102 jointly Texel-tuned MG/EG parameters** (trained via multi-threaded Adam in `tools/texel_tune.c` over 1.42M quiet labeled positions, Val MSE `0.057215`): 24-point tapered PSTs, material, piece mobility curves, 4096-entry per-thread Pawn Hash Table (passed, candidate passed, connected passed, doubled, isolated/half-open isolated, backward, and separate rank-scaled connected vs. phalanx pawns).
  - **Threats & Safe King-Ring Checks**: pawn/minor/rook piece threats (including minor/rook attacks on weak pawns & minors), undefended hanging pieces and pawns, safe pawn-push threats, and safe N/B/R/Q king-ring checks.
  - Dynamic passed-pawn evaluation (rook behind/in front of passer, endgame king proximity, tunable enemy-blockaded passer discount, piece-attacked/defended stop-square and unattacked-path bonuses, free/clear-path bonuses, and Rule of the Square for unstoppable pawn-endgame passers).
  - Safe mobility, supported/unsupported knight & bishop outposts, pawn-protected minors, knight/rook pawn-count affinity, bishop/knight/rook pair imbalances, bishop-color rammed & enemy pawn interactions, single-bishop color-complex (bad bishop) penalty, connected rooks, rook-queen batteries, open/semi-open/7th-rank rooks, castled king pawn-shield + open/semi-open king files + king pawnless-flank penalty + enemy pawn storm + quadratic attack-zone safety, mop-up, opposite-colored bishop scaling, drawish pawnless/1-pawn endgame scaling, and 50-move progress scaling.
  - **Built-in 24 KB exact KPK retrograde bitbase** (196,608 states) + `KBNK` matching-color corner drive, `KBPK` wrong-bishop rook-pawn draw, and `KQKP` 7th-rank recognizers.
  - **Syzygy 3–7 Piece Tablebases** (MIT Fathom, zero-conversion direct bitboard pass-through, in-search WDL + root DTZ, piece-count-aware probe depth to prevent 6/7-piece disk thrashing, `UseSyzygy` toggle, `tbhits` reporting).
  - **Felicity 3–5 Piece DTM Tablebases** (optional MIT `nguyenpham/FelicityEgtb` prober): exact shortest-mate distance (`Mate in N`), full DTM PV line, 50-move-rule safety check (`halfmove_clock + dtm_plies <= 100`), `UseFelicity` toggle, optional root-DTM probing (`FelicityRootProbe`), and on-demand `felicity` UCI / `--felicity` CLI endgame checking.
  - **Embedded 1991 Opening Book & Personality Modes** (`src/book.c`, `src/gambit_book.h`, `src/eval.c`): strict legality validation and transposition matching (`OwnBook`), optional **`GambitMode`** (**72 curated White/Black gambit lines** up to 28 plies deep, empirically weight-tuned over 6,000 games — the complete 50-line **GambitSuite2008** repertoire plus **Caro-Kann Fantasy & Rasa-Studier, Catalan, Göring, Milner-Barry, Bellon, English Jaenisch, Réti, Lisitsin, Traxler, Semi-Slav Marshall, Icelandic-Palme, Muzio, Halloween, Rousseau, Englund, Tennison, Cochrane, Stafford, Vienna, Elephant, and Queen's Gambit**), and optional **`SpeculativeMode`** (romantic, Tal-like middlegame with softened MG pawn weight, `+35%` MG mobility, `+60%` king-attack danger, and `+40%` pawn-storm pressure).
- **Playing Style**: Classical, active, and tactically sharp by default—values piece mobility, bishop pair, connected rooks, outposts, and concrete kingside attacks, paired with clinical endgame conversion. Enable `GambitMode` and/or `SpeculativeMode` for romantic, sacrificial chess.

---

## UCI Identification & Options

- `id name KnightStalker 2026.11`
- `id author KnightStalker 2026 Team`

| Option | Type | Default | Range / Values |
| :--- | :--- | :--- | :--- |
| `Hash` | spin | `64` | `1` – `8192` MB (64-bit) / `1024` MB (32-bit) |
| `Threads` | spin | `1` | `1` – `64` |
| `OwnBook` | check | `true` | `true` / `false` |
| `GambitMode` | check | `false` | `true` / `false` (steer into classic gambit lines from the embedded opening book) |
| `SpeculativeMode` | check | `false` | `true` / `false` (romantic/aggressive middlegame: +60% king attack, +35% mobility, softened MG pawn weight) |
| `UCI_LimitStrength` | check | `false` | `true` / `false` (limit playing strength to the `UCI_Elo` rating) |
| `UCI_Elo` | spin | `1500` | `1000` – `3050` (calibrated against Stockfish `UCI_Elo` using hardware-independent node budgets and top-K candidate selection) |
| `Ponder` | check | `false` | `true` / `false` |
| `Move Overhead` | spin | `10` | `0` – `5000` ms |
| `UseSyzygy` | check | `true` | `true` / `false` (enable/disable Syzygy probing without clearing path) |
| `SyzygyPath` | string | `<empty>` | Path(s) to `.rtbw`/`.rtbz` files (`:` on Linux/macOS/Android, `;` on Windows) |
| `SyzygyProbeDepth` | spin | `1` | `1` – `100` |
| `Syzygy50MoveRule` | check | `true` | `true` / `false` |
| `SyzygyProbeLimit` | spin | `7` | `0` – `7` pieces |
| `UseFelicity` | check | `true` | `true` / `false` (enable/disable Felicity DTM probing without clearing path) |
| `FelicityPath` | string | `<empty>` | Path to Felicity 3–5 piece `.fegtb` chess tablebase folder |
| `FelicityRootProbe` | check | `false` | `true` / `false` (root-only exact DTM move when 50-move safe) |
| `Clear Hash` | button | — | Clears transposition table |

### Felicity Endgame Check (Analysis & Study)
- **CLI**: `./knightstalker2026-x86_64 --felicity /path/to/felicity-chess "8/8/8/1p6/5P2/8/2k2PK1/8 w - - 0 1"`
- **UCI**: Set `setoption name FelicityPath value /path/to/felicity-chess`, then send `felicity` (checks current board) or `felicity <fen>` to print the exact DTM verdict, 50-move safety status, full shortest-mate PV, and optional Syzygy comparison.

---

## Usage & Installation

- **Windows**: Download `knightstalker2026-win64.exe` (or `win32.exe`) and add it as a UCI engine in Arena, BanksiaGUI, CuteChess, Nibbler, or Lucas Chess. No extra DLLs required.
- **Linux**: Download `knightstalker2026-x86_64`, run `chmod +x knightstalker2026-x86_64`, and register it in any UCI GUI or CLI (`./knightstalker2026-x86_64 --bench 13 1`).
- **macOS**: Download `knightstalker2026-macos-arm64` (Apple Silicon) or `knightstalker2026-macos-x86_64` (Intel), then run:
  ```bash
  chmod +x knightstalker2026-macos-arm64
  xattr -d com.apple.quarantine knightstalker2026-macos-arm64 2>/dev/null || true
  ```
  and add it to BanksiaGUI, Hiarcs Chess Explorer, Scid vs. Mac, or Nibbler.
- **Android (OEX)**: Install `knightstalker2026-android-oex.apk` and select **KnightStalker 2026** in DroidFish, Chess for Android, Acid Ape Chess, Chessis, or Analyze This. To use 3–5 (or 6–7) piece Syzygy tablebases, point `SyzygyPath` to your `.rtbw`/`.rtbz` folder in the GUI's engine settings.

---

## Verified Benchmarks (Intel Core Ultra 7 265)

- **Perft (6 CPW positions, 100% exact)**:
  - Startpos d=5 (64-bit / 32-bit): `4,865,609` in **17 ms (286 Mnps)** / **32 ms (152 Mnps)**
  - Startpos d=6 (64-bit): `119,060,324` in **365 ms (326 Mnps)**
- **Search Speed & Determinism (`--bench 13 1`)**:
  - Exact `577,913` nodes on both 64-bit (**183 ms, 3.16 Mnps**) and 32-bit (**280 ms, 2.06 Mnps**) — **`+5.0%` zero-functional-change NPS** vs `v2026.9` (`--bench 16 1`: `2.98–3.05 Mnps`)
- **Lazy SMP Scaling (QGD middlegame, `movetime 1500ms`, `Hash=64`)**:
  - `1T`: depth 19 / `3.02 Mnps`
  - `2T`: `6.20 Mnps` (`2.05×`)
  - `4T`: depth 20 / `6.73 Mnps`
  - `8T`: depth 20 / `19.47 Mnps` (`6.45×`)
  - `16T`: depth 20 / **`29.40 Mnps`** (`42.6M` nodes in `1.45s`)
- **Calibrated Playing Strength (`fastchess` gauntlets & A/B matches, `tc=8+0.08`, `Hash=64`, `OwnBook=false`)**:
  - **~3060–3090 CCRL Blitz (1T)** (~3250–3350 multi-threaded + Syzygy; **`~2997` on Stockfish `UCI_Elo`** via `57.0%` vs `SF 2950` and `42.0%` vs `SF 3050`; **`+12.2 ± 25.2 Elo`** over `v2026.9` across 200 games / **`+10.4 ± 18.5 Elo`** across 400 games combined, **`+89 Elo`** cumulative over `v2026.7`, and **`+470 Elo` cumulative over `v2026.0`** across 1,700+ head-to-head games).
  - **`GambitMode` + `SpeculativeMode` combined (`v2026.11`, 72-line tuned book)**: **~3045–3075 CCRL Blitz (1T)** (`48.10%`, `-13.2 ± 15.3 Elo` vs default `v2026.10` across 1,000 games — **`+38.2 Elo`** over `v2026.10`'s 55-line book, scoring **`55.10%` as White**!).

---

## Building from Source

Requires a C23 + C++20 compiler (`gcc`/`g++` 14+ or `clang` 18+; pass `WITH_FELICITY=0` for a pure-C23 build without Felicity DTM); cross-compiling Windows, macOS, and Android static-PIE binaries uses `zig cc`/`zig c++` (plus Android SDK build-tools `aapt2`, `d8`, `zipalign`, `apksigner` for the OEX APK).

```bash
make all          # knightstalker2026-x86_64 (64-bit) & knightstalker2026-x86 (32-bit)
make NATIVE=1 all # Native CPU tuning (-march=native)
make pgo          # Profile-guided optimization build (64-bit)
make asan         # AddressSanitizer + UndefinedBehaviorSanitizer debug build
make windows      # Standalone Windows 64-bit & 32-bit (.exe, native Win32 threads)
make macos        # macOS Apple Silicon (arm64) & Intel (x86_64) Mach-O binaries
make android      # Static-PIE Android binaries (arm64, armv7, x86_64, x86)
make android-oex  # Signed Android Open Exchange APK (com.knightstalker2026.uci)
make release-all  # Build Linux, Windows, macOS, and Android OEX targets
make test         # Version, Perft, and depth-13 bench on 64- & 32-bit
```
