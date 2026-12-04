# Junqi AI Framework

This repository contains a C++17 player and local referee for two-player Junqi (军棋, also called Luzhanqi), along with a Python arena for local matches.

- `rules.cpp` implements the 12×5 board, road and railway movement, railway turns for engineers, camp and headquarters rules, and combat. The quiet-move rule supports shared or per-side counting and configurable adjudication.
- `protocol.cpp` implements Protocol 1.0 over standard input and output. It accepts both `INFO 1.0` and `INFORMATION 1.0`, checks message order, and passes a time and work budget to the strategy. The player supports `--silent-stderr 1` for platforms that merge its output streams.
- `observation.cpp` tracks positions from each player's point of view. `belief.cpp` tracks the possible types of enemy pieces using public events and piece inventories.
- `strategy.cpp` includes a random legal-move baseline and a heuristic that scores legal moves using capture estimates and positional features.
- `arena.py` runs the player programs and `junqi_referee` as separate processes. Each player receives its own deployment and public events through the match protocol. The arena records wins, draws, losses, faults by role, and response times. With at least two complete pairs that match by seed and layout hash, it reports a paired bootstrap 95% interval for the score rate.

## Directory Structure

```text
junqi-framework/
├── include/junqi/
│   ├── rules.hpp          # Board geometry, legal move generation, combat, quiet-31 rules
│   ├── budget.hpp         # Wall-clock & work deadline enforcement
│   ├── belief.hpp         # Enemy piece-type constraints
│   ├── observation.hpp    # Player-side board and public observations
│   ├── layout.hpp         # Valid random deployment generator
│   ├── protocol.hpp       # Protocol 1.0 session state machine
│   ├── referee.hpp        # Isolated local referee (never linked into player)
│   └── strategy.hpp       # Pluggable baseline strategies (random / heuristic)
├── src/                   # C++17 implementations & CLI entrypoint (main.cpp)
├── tools/
│   ├── referee_main.cpp   # Standalone local referee executable
│   ├── arena.py           # Seat-swapped matches and paired score statistics
│   └── differential_test.py # Independent legal-move comparison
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

On Windows, use PowerShell and MinGW-w64 `g++`.

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

On Linux or macOS, use `make` with a C++17 compiler.

```bash
make all
```

This builds three executables in `build/`.

- `junqi_player(.exe)` — Protocol 1.0 player with built-in `heuristic` & `random` baselines
- `junqi_referee(.exe)` — Isolated local referee
- `junqi_tests(.exe)` — C++17 unit test suite

### 2. Run Verification Suite

The Windows build passed the C++ framework tests and all 15 Python arena contract tests. The independent Python move generator agreed with the C++ referee on **56,217 legal moves across 3,120 synthetic positions**.

```powershell
# C++17 unit tests
.\build\junqi_tests.exe

# Arena contract tests (15 tests)
python tests/arena_tests.py

# Independent legal-move oracle (3,120 positions / 56,217 moves)
python tools/differential_test.py --referee build/junqi_referee.exe
```

### 3. Run an Automated Paired Match

Run `heuristic` against `random` for four games in two pairs. The players swap seats within each pair. The output path must be new.

```powershell
python tools/arena.py `
  --referee build/junqi_referee.exe `
  --player build/junqi_player.exe `
  --mode heuristic --opponent random `
  --games 4 --time-ms 200 --quiet-policy mover --quiet-count shared `
  --output results/smoke_match.json
```

---

## Adding a Strategy

Pass a callable matching `jq::DecisionFunction` to `ProtocolSession` in `src/main.cpp`. It receives the current `Observer`, the rules, the RNG, and the decision budget, and returns a legal `jq::Move`. See `chooseHeuristicMove` in `src/strategy.cpp` for an example.

---

## License

Released under the [MIT License](LICENSE).
