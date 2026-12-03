# ECE 309 · Final Project — Skills, Memory, and Command Policy

MiniHarness extends the conversation and tool-use components from Projects 2 and 3 with memory, context selection, command policies, and skills.

The source snapshots are maintained separately for now. The build instructions below apply to the local project source.

## 1. Previous projects

The conversation, sentinel scanner, tool registry, workspace resolution, and calculator implementations are carried over unchanged from [Project 2](https://github.com/kesavlak12007/ece309-project2) and [Project 3](https://github.com/kesavlak12007/ece309-project3).

## 2. Build and test (Linux / WSL2)

```bash
cmake -S . -B build -DUSE_P2_REFERENCE=OFF -DUSE_P3_REFERENCE=OFF -DMH_WERROR=ON -DMH_SANITIZE=ON
cmake --build build -j
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build --output-on-failure
```

The build includes the MiniHarness CLI, previous-project regression tests, and final-project tests.

## 3. Try the harness

```bash
./build/miniharness --script scripts/memory_demo.script
./build/miniharness --script scripts/policy_demo.script
./build/miniharness --script scripts/skills_demo.script
```

Commands in the policy demo are simulated, not executed. Demos for unfinished components will not yet pass.

## 4. Development

See [development progress](https://github.com/kesavlak12007/ece309-final_project/issues/1) for the current implementation and testing status.

The previous-project implementations are original carry-over work. Final-project implementation and test additions in this development example are AI-assisted; this is not an independently student-authored submission.
