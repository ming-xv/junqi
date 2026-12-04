# Junqi Public-Information AI Framework (C++17 + Python Arena)

A clean, zero-dependency **C++17** development framework, isolated local referee, and automated paired-seat evaluation arena for **2-player Junqi (军棋 / Luzhanqi)** following the official **Protocol 1.0** (`INFO`/`INFORMATION`, `START`, `ARRAY`, `GO`, `BESTMOVE`, `RESULT`, `END`).

> Designed as a rock-solid engineering foundation for building, testing, and benchmarking imperfect-information Junqi AI engines (search, Bayesian belief modeling, NNUE, or RL) without spending weeks debugging rules, coordinate mirroring, or competition platform quirks.

---

## Key Features

- **Exact Rules & Board Engine (`include/junqi/rules.hpp`, `src/rules.cpp`)**:
  - 12×5 board geometry, road & railway connectivity, Engineer multi-turn railway BFS, Camp protection, HQ restrictions, combat resolution, and configurable 31-ply quiet-move termination (`shared` / `per-side`, `mover` / `next` loses).
  - Verified against an independent standard-library Python legal-move oracle (`tools/differential_test.py`, **56,217 legal moves across 3,120 synthetic positions**).
- **Competition-Ready Protocol 1.0 Shell (`protocol.hpp/.cpp`, `main.cpp`)**:
  - Supports both `INFO 1.0` and `INFORMATION 1.0` handshakes, strict phase validation, deadline/work budgets (`budget.hpp`), and automatic Windows merged `stdout`/`stderr` pipe protection (`silent-stderr`).
- **Strictly Public-Information State & Hard-Domain Tracker (`observation.hpp/.cpp`, `belief.hpp/.cpp`)**:
  - Tracks only public observations from your seat's perspective (zero hidden-info leakage), maintaining exact feasible piece-type bitmasks for every enemy token.
- **Isolated Local Referee & Paired-Seat Arena (`referee.hpp/.cpp`, `tools/referee_main.cpp`, `tools/arena.py`)**:
  - Only the standalone `junqi_referee` process sees both deployments; players communicate exclusively via official Protocol 1.0 stdin/stdout.
  - Supports symmetric seat-swapping pairs, crash/timeout/illegal-move attribution, Elo & 95% confidence intervals, verified by **15 contract tests** (`tests/arena_tests.py`).
- **Pluggable AI Strategy Interface (`include/junqi/strategy.hpp`, `src/strategy.cpp`)**:
  - Includes `random` and lightweight 1-ply `heuristic` baselines. Drop in your own search / belief / neural evaluation by implementing a single `DecisionFunction`.

---

## Directory Structure

```text
junqi-framework/
├── include/junqi/
│   ├── rules.hpp          # Board geometry, legal move generation, combat, quiet-31 rules
│   ├── budget.hpp         # Wall-clock & work deadline enforcement
│   ├── belief.hpp         # Exact public feasible-type domain tracker
│   ├── observation.hpp    # Strictly public-information game state observer
│   ├── layout.hpp         # Valid random deployment generator
│   ├── protocol.hpp       # Protocol 1.0 session state machine
│   ├── referee.hpp        # Isolated local referee (never linked into player)
│   └── strategy.hpp       # Pluggable baseline strategies (random / heuristic)
├── src/                   # C++17 implementations & CLI entrypoint (main.cpp)
├── tools/
│   ├── referee_main.cpp   # Standalone local referee executable
│   ├── arena.py           # Automated paired-seat match runner (Elo & 95% CI)
│   └── differential_test.py # Independent 56,217-move legal-move oracle
├── tests/
│   ├── framework_tests.cpp # Core C++17 unit tests
│   └── arena_tests.py      # 15 Arena contract unit tests
├── config/default.ini     # Default runtime configuration
├── build.ps1              # Windows (MinGW-w64 g++) build script
└── Makefile               # Linux / macOS build script
```

---

## Quick Start

### 1. Build

**Windows (PowerShell + MinGW-w64 `g++`):**
```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

**Linux / macOS:**
```bash
make all
```

This builds three executables in `build/`:
- `junqi_player(.exe)` — Protocol 1.0 player with built-in `heuristic` & `random` baselines
- `junqi_referee(.exe)` — Isolated local referee
- `junqi_tests(.exe)` — C++17 unit test suite

### 2. Run Verification Suite

```powershell
# C++17 unit tests
.\build\junqi_tests.exe

# Arena contract tests (15 tests)
python tests/arena_tests.py

# Independent legal-move oracle (3,120 positions / 56,217 moves)
python tools/differential_test.py --referee build/junqi_referee.exe
```

### 3. Run an Automated Paired Match

Pit the built-in `heuristic` baseline against `random` over 4 paired games (swapping first/second seats):

```powershell
python tools/arena.py `
  --referee build/junqi_referee.exe `
  --player build/junqi_player.exe `
  --mode heuristic --opponent random `
  --games 4 --time-ms 200 --quiet-policy mover --quiet-count shared `
  --output results/smoke_match.json
```

---

## Plugging In Your Own AI

Implement `jq::DecisionFunction` in `src/strategy.cpp` (or your own module) and wire it into `ProtocolSession` in `src/main.cpp`:

```cpp
jq::Move myEngineDecide(const jq::Observer& obs,
                        const jq::RulesConfig& rules,
                        std::mt19937_64& rng,
                        jq::Budget& budget) {
    // 1. Read legal moves: auto moves = jq::legalMoves(obs.board, 0);
    // 2. Inspect public enemy domains: obs.belief.domain[eid]
    // 3. Run your search / belief inference / neural evaluator within `budget`
    // 4. Return the chosen jq::Move
}
```

---

## License

Released under the [MIT License](LICENSE).
