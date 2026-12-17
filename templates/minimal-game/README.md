# Minimal Game Template

A compileable WaterEngine project template demonstrating device input, fixed tick simulation,
headless replay, deterministic tests, and the generic module-dependency checker.

## Build and test

From the repository root (Windows x64 VS developer prompt):

```bat
cmake -S templates\minimal-game -B build\minimal-game -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build\minimal-game
ctest --test-dir build\minimal-game --output-on-failure --no-tests=error
build\minimal-game\minimal_headless.exe
build\minimal-game\minimal_headless.exe --tamper
build\minimal-game\minimal_game.exe
python templates\ai-workflow\scripts\check_architecture.py --project templates\minimal-game --verify-negatives
```

Expected:

- `ctest` passes `minimal.input`, `minimal.simulation`, `minimal.replay`, `minimal.invalid`,
  and (when Python is available) `minimal.architecture`.
- `minimal_headless` prints `MINIMAL_REPLAY_OK ticks=120 ...`; `--tamper` prints `MINIMAL_REPLAY_FIRST_DIFF tick=10`.
- `minimal_game` prints `MINIMAL_APP ticks=120 ...`.
- `check_architecture.py` prints `ARCH PASS` and negative checks pass.

## Architecture contract

- `input` maps physical actions to `waterengine::input::Frame` via `ButtonLatch`; it depends on no project module.
- `simulation` depends on `input` and engine public headers only.
- `session` stores fixed-tick input history and replays deterministically.
- `app` and `headless` assemble input, simulation and session; tests only use public module interfaces.
- `architecture.json` declares module paths, allowed module dependencies, forbidden headers, and CMake targets.
