# MiniHarness

MiniHarness is a C++17 command-line harness for scripted conversations. It runs tools, saves facts across sessions, and loads skills in dependency order. Command requests go through permission checks and return simulated results. The harness can trim the context sent to the model while keeping the full transcript.

See the [project specification](Final_spec.md) for the requirements and the [design log](docs/design-log-final.md) for design choices, measurements, and tool use.

## Build and test on Linux or WSL2

Use a C++17 compiler and CMake 3.16 or later. From the repository root, build in a sibling directory:

```bash
build_dir=../miniharness-build
cmake -S . -B "$build_dir" -DUSE_P2_REFERENCE=OFF -DUSE_P3_REFERENCE=OFF \
  -DMH_WERROR=ON -DMH_SANITIZE=ON
cmake --build "$build_dir" -j
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir "$build_dir" --output-on-failure -V
```

CTest runs `test_p2`, `test_loop`, `test_final`, and the end-to-end suite. The Linux verification passed 14 P2 tests, 9 P3 tests, 31 final tests, and 11 end-to-end sessions.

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

| Component | Files |
|---|---|
| Heap and LRU cache | `include/util/min_heap.h`, `include/util/lru_cache.h` |
| Memory and context | `include/memory/memory_index.h`, `src/memory/memory_index.cpp`, `src/memory/context_builder.cpp` |
| Command policies | `src/policy/policies.cpp`, `src/policy/policy_chain.cpp` |
| Skill dependency graph and search | `src/skills/dep_graph.cpp`, `src/skills/skill_index.cpp` |
| Final tests | `tests/final/test_final.cpp` |

The conversation, sentinel scanner, tool registry, workspace, and calculator code come from the supplied completed P3 archive, which includes the P2 work. The build above uses that code with both reference flags off.
