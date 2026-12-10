# KnightStalker 2026

A fast, standalone **pure 64-square magic-bitboard ISO C23 UCI chess engine** for **Linux (64/32-bit)**, **Windows (64/32-bit)**, **macOS (Apple Silicon & Intel)**, and **Android (Open Exchange / OEX APK)**.

---

## Features

- **Pure 64-Square Plain Magic Bitboards** (`src/bitboard.c`, `src/board.c`, `src/movegen.c`):
  - 128 verified magic constants (800 KB rook + 41 KB bishop tables, `< 1 ms` startup).
  - Packed 16-bit `Move`, O(1) pinned-piece legality checking (including castling & horizontal/diagonal en-passant pins), exact bitboard `gives_check`, and exact bitboard X-ray `see_exact`.
- **Lockless 4-Way Cache-Line Zobrist Transposition Table** (`src/tt.c`):
  - 64-byte aligned buckets using Hyatt lockless XOR (`_Atomic uint64_t`), mate-ply normalization, `hashfull` reporting, and **up to 8192 MB Hash** on 64-bit (`1024 MB` on 32-bit) with instant demand-zeroed allocation.
- **Lazy SMP Multi-Threading & Modern Search** (`src/search.c`):
  - `1–64` threads with depth staggering and shared lockless TT.
  - 128-ply search & full triangular PV, Interior PVS, `128×64` logarithmic LMR, **Singular Extensions + Multi-Cut**, **ProbCut**, uncapped **Adaptive Null-Move Pruning** with dynamic zugzwang guard, Reverse Futility Pruning, Razoring, IIR, LMP, Futility Pruning, SEE pruning, gradual aspiration windows, and staged move ordering (`TT -> MVV-LVA/SEE/CapHist -> 2 Killers -> Countermove -> Butterfly + 1-ply ContHist + 2-ply Follow-up History w/ Malus`).
  - Full FIDE draw rules (O(1) Zobrist repetition, 50-move rule, insufficient material), underpromotions, forced-mate solver (`go mate N`), node-fraction time management, `Move Overhead`, and `Ponder`/`ponderhit`.
- **Bitboard Tapered Evaluation & Endgame Knowledge** (`src/eval.c`, `src/endgame.c`, `src/syzygy.c`):
  - 24-point MG/EG PeSTO PSTs, 4096-entry per-thread Pawn Hash Table (passed, doubled, isolated, connected/phalanx pawns), safe mobility, supported knight outposts, bishop pair, open/semi-open/7th-rank rooks, king pawn-shield + quadratic attack-zone safety, mop-up, and opposite-colored bishop scaling.
  - **Built-in 24 KB exact KPK retrograde bitbase** (196,608 states) + `KBNK` matching-color corner drive, `KBPK` wrong-bishop rook-pawn draw, and `KQKP` 7th-rank recognizers.
  - **Syzygy 3–7 Piece Tablebases** (MIT Fathom, zero-conversion direct bitboard pass-through, in-search WDL + root DTZ, `tbhits` reporting).
  - **Embedded Opening Book** (`src/book.c`) with strict legality validation and transposition matching (`OwnBook`).

---

## UCI Identification & Options

- `id name KnightStalker 2026`
- `id author KnightStalker 2026 Team`

| Option | Type | Default | Range / Values |
| :--- | :--- | :--- | :--- |
| `Hash` | spin | `64` | `1` – `8192` MB (64-bit) / `1024` MB (32-bit) |
| `Threads` | spin | `1` | `1` – `64` |
| `OwnBook` | check | `true` | `true` / `false` |
| `Ponder` | check | `false` | `true` / `false` |
| `Move Overhead` | spin | `10` | `0` – `5000` ms |
| `SyzygyPath` | string | `<empty>` | Colon-separated path(s) to `.rtbw`/`.rtbz` files |
| `SyzygyProbeDepth` | spin | `1` | `1` – `100` |
| `Syzygy50MoveRule` | check | `true` | `true` / `false` |
| `SyzygyProbeLimit` | spin | `7` | `0` – `7` pieces |
| `Clear Hash` | button | — | Clears transposition table |

---

## Verified Benchmarks (Intel Core Ultra 7 265)

- **Perft (6 CPW positions, 100% exact)**:
  - Startpos d=5 (64-bit / 32-bit): `4,865,609` in **17 ms (286 Mnps)** / **32 ms (152 Mnps)**
  - Startpos d=6 (64-bit): `119,060,324` in **365 ms (326 Mnps)**
- **Search Speed & Determinism (`--bench 13 1`)**:
  - Exact `688,115` nodes on both 64-bit (**194 ms, 3.55 Mnps**) and 32-bit (**260 ms, 2.65 Mnps**)
- **Lazy SMP Scaling (QGD middlegame, `movetime 1500ms`, `Hash=64`)**:
  - `1T`: depth 19 / `3.02 Mnps`
  - `2T`: `6.20 Mnps` (`2.05×`)
  - `4T`: depth 20 / `6.73 Mnps`
  - `8T`: depth 20 / `19.47 Mnps` (`6.45×`)
  - `16T`: depth 20 / **`29.40 Mnps`** (`42.6M` nodes in `1.45s`)
- **Estimated Playing Strength**: ~2800–2950 CCRL Blitz (1T), ~2950–3100 (multi-threaded + Syzygy).

---

## Building from Source

Requires a C23 compiler (`gcc` 14+ or `clang` 18+); cross-compiling Android static-PIE binaries uses `zig cc` and Android SDK build-tools (`aapt2`, `d8`, `zipalign`, `apksigner`).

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

## Android OEX Installation

Download `knightstalker2026-android-oex.apk` from the [Releases](../../releases) page, install it on your Android device (supports `arm64-v8a`, `armeabi-v7a`, `x86_64`, `x86`, Android 5.0–17), and select **KnightStalker 2026** in any OEX-compatible chess GUI (DroidFish, Chess for Android, Acid Ape Chess, Chessis, Analyze This, etc.).
