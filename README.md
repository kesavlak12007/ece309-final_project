# ECE 309 · Final Project — Skills, Memory, and Command Policy

MiniHarness is a scripted conversational harness with tool calls, persistent memory, simulated command policies, and dependency-ordered skills. Its context selector trims the messages sent to the model while preserving the complete conversation for saving.

**Provenance.** AI generated the graded final-project implementations and 23 additional tests using the supplied starter and imported P2/P3 work. AI also assisted with this README and the [design log](docs/design-log-final.md), which describes the implementation and measured results. The [project specification](Final_spec.md) gives the original contracts.

## Build and test on Linux or WSL2

Use a C++17 compiler and CMake 3.16 or later. From the repository root, build in a sibling directory:

```bash
build_dir=../miniharness-build
cmake -S . -B "$build_dir" -DUSE_P2_REFERENCE=OFF -DUSE_P3_REFERENCE=OFF \
  -DMH_WERROR=ON -DMH_SANITIZE=ON
cmake --build "$build_dir" -j
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir "$build_dir" --output-on-failure -V
```

CTest runs `test_p2`, `test_loop`, `test_final`, and the original end-to-end suite against `miniharness`. The independent Linux run passed 14 P2 tests, 9 P3 tests, 31 final tests, and 11 end-to-end sessions.

## Run the demos

The fixtures supply the scripted user input, including `y` and `n` for the policy demo’s two confirmation prompts. `run_command` reports simulated results without launching commands. The context demo keeps two recent messages and uses a 1,450-token budget.

```bash
(
  set -e
  build_dir=../miniharness-build
  runtime_dir=$(mktemp -d)
  trap 'rm -rf -- "$runtime_dir"' EXIT
  for demo in memory_demo policy_demo skills_demo context_demo; do
    cp -R tests/e2e/workspace "$runtime_dir/$demo"
  done
  export UBSAN_OPTIONS=halt_on_error=1

  "$build_dir/miniharness" --workspace "$runtime_dir/memory_demo" \
    --script scripts/memory_demo.script --memory "$runtime_dir/memories.txt" \
    < tests/e2e/memory_demo.input
  "$build_dir/miniharness" --workspace "$runtime_dir/policy_demo" \
    --script scripts/policy_demo.script --audit "$runtime_dir/audit.tsv" \
    < tests/e2e/policy_demo.input
  "$build_dir/miniharness" --workspace "$runtime_dir/skills_demo" \
    --skills skills --script scripts/skills_demo.script < tests/e2e/skills_demo.input
  "$build_dir/miniharness" --workspace "$runtime_dir/context_demo" \
    --skills skills --script scripts/context_demo.script --context-budget 1450 --keep-recent 2 \
    --save "$runtime_dir/context.txt" < tests/e2e/context_demo.input
)
```

## Source map

| Component | Files and provenance |
|---|---|
| Heap and LRU | AI implementations in `include/util/min_heap.h` and `include/util/lru_cache.h`. |
| Memory and context | AI changes in `include/memory/memory_index.h`, `src/memory/memory_index.cpp`, and `src/memory/context_builder.cpp`. |
| Command policies | AI implementations in `src/policy/policies.cpp` and `src/policy/policy_chain.cpp`. |
| Skills | AI implementations in `src/skills/dep_graph.cpp` and `src/skills/skill_index.cpp`. |
| Final tests | `tests/final/test_final.cpp` contains eight starter examples and 23 AI-authored additions. |
| Imported P2/P3 | `include/core/conversation.h`, `include/core/sentinel_scanner.h`, `src/core/conversation.cpp`, `src/core/sentinel_scanner.cpp`, `include/tools/tool_registry.h`, `src/tools/tool_registry.cpp`, `src/tools/workspace.cpp`, and `src/tools/calculator_eval.cpp`. |

The eight imported files are already present from the supplied completed P3 archive, which also carries the P2 work. The normal build uses these files with both reference flags OFF. `src/core/README.md` and `src/tools/README.md` preserve the starter’s historical import instructions. The other infrastructure, original test fixtures, and instructor reference files come from the starter.
