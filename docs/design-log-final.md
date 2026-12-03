# MiniHarness Design Log

MiniHarness uses eight P2/P3 files from the supplied completed P3 archive. Both reference flags were OFF. AI generated the graded implementations and 23 added tests and assisted with documentation, explanations and verification. The original examples and harness infrastructure come from the starter. Independent student authorship and compliance with the course’s restricted-AI rules require separate evidence.

The independent A6 run used Debian 12 aarch64 in QEMU, GNU C++ 12.2.0, C++17, CMake/CTest 3.25.1, an unset build type, warnings as errors, ASan and UBSan. All four CTest groups passed.

## 1. LRU cache

The hash map finds a node by key. The cache owns the nodes, and a handwritten doubly linked list orders them from most to least recently used. On a hit in the middle, `unlink` sets the predecessor’s `next` to the successor and the successor’s `prev` to the predecessor. `push_front` sets the moved node’s `prev` to null and its `next` to the old head, sets the old head’s `prev` to the moved node, and updates `head_`. The tail stays in place. A hit on the head skips the relink.

On a full-cache insertion, `unique_ptr` guards the new node before eviction. The cache erases the old tail’s map entry, sets its predecessor’s `next` to null, moves `tail_` to that predecessor, and deletes the victim. A sole victim leaves both endpoints null. The cache inserts the replacement’s map entry and releases the guard into `push_front`. This sets `prev` to null, `next` to the current head, the former head’s `prev` to the new node if present, and `tail_` to the new node if empty. It finishes by updating `head_`. Zero capacity skips insertion. Bounded relinking and normal hashing give expected constant-time lookup and erasure and amortized constant-time insertion, excluding allocation and key or value processing. List lookup would add a linear scan.

## 2. Heap and `top_k`

The array represents a complete binary tree whose children rank at least as high as their parents. The root is the worst retained candidate. After the heap fills, better items replace it through logarithmic pop and push operations. Selection takes O(n log k) for k at least two, plus bounded extraction and reversal. The scan is linear at k equal to one and returns immediately at zero. Full sorting takes O(n log n), which selection approaches as k approaches n. For 100,000 integers at seed 309 and k equal to ten, A6 measured 8.51446 ms for selection and 71.406 ms for sorting. The largest-ten vectors agreed exactly.

## 3. BST height

Height counts nodes on the longest root-to-leaf path, with zero for an empty tree. Inserting IDs 1 through 1,000 produced height 1,000 in order and 25 after shuffling with seed 309 in the recorded toolchain. Memory IDs increase as facts are added, so ordered insertion into the unbalanced tree extends an all-right spine. Lookup costs O(h), which reaches linear time on that spine. The shuffled measurement describes one permutation. Maintaining AVL heights and rotating after updates would bound height logarithmically. The required implementation uses an unbalanced tree.

## 4. Three colors in DFS

An edge points from a dependent to its prerequisite. DFS visits prerequisites in insertion order and appends each vertex after its children. The diamond `a → b`, `a → c`, `b → d`, `c → d` yields `d, b, c, a`. The second encounter with `d` finds a black, finished vertex and skips it. Gray marks the active path and white means unseen. A gray edge closes a cycle and the error reports its active-path slice. A single visited flag could mistake sharing for a cycle or miss a real back edge. Tree post-order also processes children first. Graph sharing requires the extra state.

## 5. Inverted index and linear scan

Normalized distinct words contribute one posting per document. Search reads only the query terms’ posting lists and accumulates scores for matching IDs. The bounded heap favors higher scores and then smaller IDs. For M matches, ranking takes O(M log(min(k, M) + 1)) for positive k. Selective terms visit fewer postings and score fewer candidates. Building the index adds setup time and storage outside the query timings.

The deterministic corpora used five queries repeated five times per method at k equal to five. Exact rankings matched before timing. Both methods used `steady_clock`, and linear search tokenized each document inside each measured call.

| Documents | Indexed ms/query | Linear ms/query |
|---|---:|---:|
| 100 | 0.0692517 | 1.23821 |
| 1,000 | 0.521225 | 12.2417 |
| 5,000 | 2.56824 | 62.2999 |

Indexed means grew with the corpus and stayed below the linear means for this batch. Shared terms have postings across the corpus, so they add scoring and ranking work as the collection grows.

## 6. Policy threat model

The default chain checks literal patterns and exact program allowlisting before marking selected programs for confirmation and checking the rate limit. A later rate denial can override Ask, and an admitted Ask can consume quota even if the user declines. The tool resolves the final decision, records it in the audit log when configured, and returns a simulation without invoking the operating system. Literal rules inspect the request text, while an allowed interpreter such as `python3` can express behavior beyond those rules. Real command isolation would require a separate execution boundary even with confirmations and quotas.

## 7. One improvement

For deployment with steadily growing memory, the improvement would be AVL balancing. It would keep lookup, insertion and deletion logarithmic under monotonic IDs, at the cost of per-node height state, rotations and additional deletion tests. The existing core preserves the specified unbalanced structure and exposes the cost of its normal insertion order.
