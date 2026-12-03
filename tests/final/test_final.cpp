// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "harness/transcript.h"
#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "tools/agent_tools.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <random>
#include <ratio>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

TEST(heap_empty_and_clear) {
    MinHeap<int> heap;
    CHECK_THROWS(heap.top(), std::out_of_range);
    CHECK_THROWS(heap.pop(), std::out_of_range);

    heap.push(42);
    CHECK_EQ(heap.size(), std::size_t{1});
    CHECK_EQ(heap.top(), 42);
    CHECK_EQ(heap.pop(), 42);
    CHECK(heap.empty());

    heap.push(9);
    heap.push(7);
    heap.push(8);
    heap.clear();
    CHECK(heap.empty());
    CHECK_EQ(heap.size(), std::size_t{0});
    CHECK_THROWS(heap.top(), std::out_of_range);
    CHECK_THROWS(heap.pop(), std::out_of_range);

    heap.push(6);
    heap.push(4);
    CHECK_EQ(heap.pop(), 4);
    CHECK_EQ(heap.pop(), 6);
    CHECK(heap.empty());
}

TEST(heap_top_k_edges) {
    const std::vector<int> items{2, 7, 3, 7, 5};
    const std::vector<int> descending{7, 7, 5, 3, 2};
    CHECK(top_k(std::vector<int>{}, 3).empty());
    CHECK(top_k(items, 0).empty());
    CHECK_EQ(top_k(items, 1), (std::vector<int>{7}));
    CHECK_EQ(top_k(items, 3), (std::vector<int>{7, 7, 5}));
    CHECK_EQ(top_k(items, items.size()), descending);
    CHECK_EQ(top_k(items, items.size() + 2), descending);
}

TEST(heap_custom_comparator) {
    const std::vector<int> values{3, 1, 4, 2};
    MinHeap<int, std::greater<int>> reverse_heap;
    for (int value : values) reverse_heap.push(value);
    CHECK_EQ(reverse_heap.top(), 4);
    CHECK_EQ(reverse_heap.pop(), 4);
    CHECK_EQ(reverse_heap.pop(), 3);
    CHECK_EQ(reverse_heap.pop(), 2);
    CHECK_EQ(reverse_heap.pop(), 1);
    CHECK_EQ(top_k(values, 2, std::greater<int>{}), (std::vector<int>{1, 2}));

    struct Record {
        int score;
        int id;
    };
    // Prefer higher scores and, on a tie, smaller IDs.
    auto worse = [](const Record& a, const Record& b) {
        if (a.score != b.score) return a.score < b.score;
        return a.id > b.id;
    };
    const std::vector<Record> records{{8, 20}, {3, 10}, {8, 5}, {8, 30}};
    MinHeap<Record, decltype(worse)> heap(worse);
    for (const Record& record : records) heap.push(record);
    CHECK_EQ(heap.top().id, 10);
    CHECK_EQ(heap.pop().id, 10);
    CHECK_EQ(heap.pop().id, 30);
    CHECK_EQ(heap.pop().id, 20);
    CHECK_EQ(heap.pop().id, 5);

    const auto best = top_k(records, 2, worse);
    REQUIRE(best.size() == 2);
    CHECK_EQ(best[0].id, 5);
    CHECK_EQ(best[1].id, 20);
}

TEST(heap_top_k_vs_sort_100000) {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    constexpr std::size_t n = 100'000;
    constexpr std::size_t k = 10;
    constexpr std::mt19937::result_type seed = 309;

    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> distribution(-1'000'000, 1'000'000);
    std::vector<int> items(n);
    for (int& item : items) item = distribution(rng);
    std::vector<int> sorted = items;

    const auto top_k_start = Clock::now();
    const auto selected = top_k(items, k);
    const auto top_k_time = Clock::now() - top_k_start;

    const auto sort_start = Clock::now();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>{});
    const auto sort_time = Clock::now() - sort_start;

    sorted.resize(k);
    const bool agree = selected == sorted;
    std::cout << "heap benchmark n=" << n << " k=" << k << " seed=" << seed
              << " top_k=" << Milliseconds(top_k_time).count() << " ms"
              << " full_sort=" << Milliseconds(sort_time).count() << " ms"
              << " agree=" << (agree ? "yes" : "no") << '\n';
    CHECK_EQ(selected, sorted);
}

TEST(lru_update_and_stats) {
    LruCache<std::string, int> cache(2);
    cache.put("a", 1);
    cache.put("b", 2);
    cache.put("a", 10);
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"a", "b"}));
    CHECK_EQ(cache.stats().hits, std::size_t{0});
    CHECK_EQ(cache.stats().misses, std::size_t{0});
    CHECK_EQ(cache.stats().evictions, std::size_t{0});

    const int* updated = cache.get("a");
    REQUIRE(updated != nullptr);
    CHECK_EQ(*updated, 10);
    CHECK(cache.get("absent") == nullptr);
    CHECK_EQ(cache.size(), std::size_t{2});
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"a", "b"}));

    CHECK(cache.contains("b"));
    CHECK(!cache.contains("absent"));
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"a", "b"}));
    CHECK_EQ(cache.stats().hits, std::size_t{1});
    CHECK_EQ(cache.stats().misses, std::size_t{1});
    CHECK_EQ(cache.stats().evictions, std::size_t{0});

    cache.put("c", 3);
    CHECK(!cache.contains("b"));
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(cache.stats().hits, std::size_t{1});
    CHECK_EQ(cache.stats().misses, std::size_t{1});
    CHECK_EQ(cache.stats().evictions, std::size_t{1});
}

TEST(lru_capacity_zero_and_one) {
    LruCache<int, std::string> zero(0);
    zero.put(1, "one");
    zero.put(2, "two");
    CHECK_EQ(zero.capacity(), std::size_t{0});
    CHECK_EQ(zero.size(), std::size_t{0});
    CHECK(zero.keys_mru_to_lru().empty());
    CHECK(!zero.contains(1));
    CHECK(zero.get(1) == nullptr);
    CHECK(zero.get(2) == nullptr);
    CHECK_EQ(zero.stats().hits, std::size_t{0});
    CHECK_EQ(zero.stats().misses, std::size_t{2});
    CHECK_EQ(zero.stats().evictions, std::size_t{0});

    LruCache<int, std::string> one(1);
    one.put(1, "one");
    const std::string* value = one.get(1);
    REQUIRE(value != nullptr);
    CHECK_EQ(*value, std::string("one"));

    one.put(1, "updated");
    CHECK_EQ(one.stats().hits, std::size_t{1});
    CHECK_EQ(one.stats().misses, std::size_t{0});
    CHECK_EQ(one.stats().evictions, std::size_t{0});
    value = one.get(1);
    REQUIRE(value != nullptr);
    CHECK_EQ(*value, std::string("updated"));

    one.put(2, "two");
    CHECK_EQ(one.capacity(), std::size_t{1});
    CHECK_EQ(one.size(), std::size_t{1});
    CHECK_EQ(one.keys_mru_to_lru(), (std::vector<int>{2}));
    CHECK(!one.contains(1));
    CHECK(one.erase(2));
    CHECK_EQ(one.size(), std::size_t{0});
    CHECK(!one.contains(2));
    CHECK(one.keys_mru_to_lru().empty());

    one.put(3, "three");
    CHECK_EQ(one.size(), std::size_t{1});
    CHECK_EQ(one.keys_mru_to_lru(), (std::vector<int>{3}));
    value = one.get(3);
    REQUIRE(value != nullptr);
    CHECK_EQ(*value, std::string("three"));
    CHECK_EQ(one.stats().hits, std::size_t{3});
    CHECK_EQ(one.stats().misses, std::size_t{0});
    CHECK_EQ(one.stats().evictions, std::size_t{1});
}

TEST(lru_erase_and_clear) {
    LruCache<int, int> cache(5);
    for (int key = 1; key <= 6; ++key) cache.put(key, key * 10);
    REQUIRE(cache.get(6) != nullptr);
    CHECK(cache.get(1) == nullptr);

    CHECK(cache.erase(6));   // head of 6, 5, 4, 3, 2
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<int>{5, 4, 3, 2}));
    CHECK(cache.erase(4));   // middle
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<int>{5, 3, 2}));
    CHECK(cache.erase(2));   // tail
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<int>{5, 3}));
    CHECK(!cache.erase(4));
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<int>{5, 3}));
    CHECK_EQ(cache.size(), std::size_t{2});

    cache.clear();
    CHECK_EQ(cache.size(), std::size_t{0});
    CHECK(cache.keys_mru_to_lru().empty());
    CHECK(!cache.contains(3));
    CHECK(!cache.contains(5));
    CHECK_EQ(cache.stats().hits, std::size_t{1});
    CHECK_EQ(cache.stats().misses, std::size_t{1});
    CHECK_EQ(cache.stats().evictions, std::size_t{1});

    cache.put(7, 70);
    cache.put(8, 80);
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<int>{8, 7}));
    // Leave both entries for the destructor to release at scope exit.
}

TEST(lru_reference_mixed_operations) {
    constexpr std::size_t capacity = 4;
    constexpr int key_count = 10;
    constexpr int steps = 500;
    std::mt19937 rng(309);
    std::uniform_int_distribution<int> choose_key(0, key_count - 1);
    std::uniform_int_distribution<int> choose_operation(0, 15);
    LruCache<int, std::string> cache(capacity);
    std::vector<std::pair<int, std::string>> model;  // Most recent first.
    std::size_t hits = 0;
    std::size_t misses = 0;
    std::size_t evictions = 0;
    std::size_t updates = 0;
    std::size_t erasures = 0;

    for (int step = 0; step < steps; ++step) {
        const int key = choose_key(rng);
        const int operation = choose_operation(rng);
        const auto entry = std::find_if(model.begin(), model.end(),
                                        [key](const auto& pair) { return pair.first == key; });
        const bool present = entry != model.end();

        if (operation < 6) {
            const std::string value = std::to_string(step);
            cache.put(key, value);
            if (present) {
                model.erase(entry);
                ++updates;
            } else if (model.size() == capacity) {
                model.pop_back();
                ++evictions;
            }
            model.insert(model.begin(), {key, value});
        } else if (operation < 12) {
            const std::string* value = cache.get(key);
            if (present) {
                REQUIRE(value != nullptr);
                CHECK_EQ(*value, entry->second);
                auto recent = std::move(*entry);
                model.erase(entry);
                model.insert(model.begin(), std::move(recent));
                ++hits;
            } else {
                CHECK(value == nullptr);
                ++misses;
            }
        } else if (operation < 14) {
            CHECK_EQ(cache.erase(key), present);
            if (present) {
                model.erase(entry);
                ++erasures;
            }
        } else if (operation == 14) {
            CHECK_EQ(cache.contains(key), present);
        } else {
            cache.clear();
            model.clear();
        }

        std::vector<int> expected_keys;
        for (const auto& pair : model) expected_keys.push_back(pair.first);
        for (int probe = 0; probe < key_count; ++probe) {
            const bool expected = std::find(expected_keys.begin(), expected_keys.end(), probe)
                                  != expected_keys.end();
            CHECK_EQ(cache.contains(probe), expected);
        }
        CHECK_EQ(cache.size(), model.size());
        CHECK_EQ(cache.keys_mru_to_lru(), expected_keys);
        CHECK_EQ(cache.stats().hits, hits);
        CHECK_EQ(cache.stats().misses, misses);
        CHECK_EQ(cache.stats().evictions, evictions);
    }

    CHECK(hits > 0);
    CHECK(misses > 0);
    CHECK(evictions > 0);
    CHECK(updates > 0);
    CHECK(erasures > 0);
}

TEST(bst_insert_remove_and_clear) {
    MemoryIndex index;
    auto check_records = [&index](const std::vector<std::uint64_t>& expected) {
        std::vector<std::uint64_t> ids;
        index.for_each_in_order([&ids](const MemoryRecord& record) {
            ids.push_back(record.id);
            CHECK_EQ(record.text, "m" + std::to_string(record.id));
        });
        CHECK_EQ(ids, expected);
        CHECK_EQ(index.size(), expected.size());
    };
    auto check_find = [&index](std::uint64_t id) {
        const MemoryRecord* record = index.find(id);
        REQUIRE(record != nullptr);
        CHECK_EQ(record->id, id);
        CHECK_EQ(record->text, "m" + std::to_string(id));
    };

    check_records({});
    CHECK_EQ(index.height(), std::size_t{0});
    CHECK(index.find(50) == nullptr);

    REQUIRE(index.insert({50, "m50"}));
    check_records({50});
    CHECK_EQ(index.height(), std::size_t{1});

    // 50 has children 30 and 80. 30 has children 20 and 40.
    // 80 has children 60 and 90, and 60 has a right child, 70.
    for (std::uint64_t id : {30, 80, 20, 40, 60, 90, 70}) {
        REQUIRE(index.insert({id, "m" + std::to_string(id)}));
    }
    const std::vector<std::uint64_t> all{20, 30, 40, 50, 60, 70, 80, 90};
    check_records(all);
    CHECK_EQ(index.height(), std::size_t{4});
    CHECK(!index.insert({60, "duplicate"}));
    CHECK(!index.remove(99));
    CHECK(index.find(99) == nullptr);
    check_find(60);
    check_records(all);
    CHECK_EQ(index.height(), std::size_t{4});

    CHECK(index.remove(20));
    CHECK(index.find(20) == nullptr);
    check_records({30, 40, 50, 60, 70, 80, 90});
    CHECK(index.remove(30));
    CHECK(index.find(30) == nullptr);
    check_records({40, 50, 60, 70, 80, 90});

    // Removing the root promotes the record for 60. Its child 70
    // must take the old successor's position under 80.
    CHECK(index.remove(50));
    CHECK(index.find(50) == nullptr);
    check_find(60);
    check_find(70);
    check_records({40, 60, 70, 80, 90});
    CHECK_EQ(index.height(), std::size_t{3});

    index.clear();
    index.clear();
    check_records({});
    CHECK_EQ(index.height(), std::size_t{0});

    REQUIRE(index.insert({10, "m10"}));
    REQUIRE(index.insert({11, "m11"}));
    CHECK(index.remove(10));
    check_records({11});
    CHECK_EQ(index.height(), std::size_t{1});
    CHECK(index.remove(11));
    check_records({});
    CHECK_EQ(index.height(), std::size_t{0});

    REQUIRE(index.insert({12, "m12"}));
    check_find(12);
    check_records({12});  // Destruction releases this remaining node.
}

TEST(bst_sequential_5000) {
    constexpr std::uint64_t length = 5'000;
    MemoryIndex index;
    for (std::uint64_t id = 1; id <= length; ++id) {
        REQUIRE(index.insert({id, "m" + std::to_string(id)}));
    }
    CHECK_EQ(index.size(), std::size_t{5'000});
    CHECK_EQ(index.height(), std::size_t{5'000});
    for (std::uint64_t id : {1, 2500, 5000}) {
        const MemoryRecord* record = index.find(id);
        REQUIRE(record != nullptr);
        CHECK_EQ(record->id, id);
        CHECK_EQ(record->text, "m" + std::to_string(id));
    }
    CHECK(index.find(length + 1) == nullptr);

    std::uint64_t next_id = 1;
    index.for_each_in_order([&next_id](const MemoryRecord& record) {
        CHECK_EQ(record.id, next_id);
        ++next_id;
    });
    CHECK_EQ(next_id, length + 1);
    index.clear();
    CHECK_EQ(index.size(), std::size_t{0});
    CHECK_EQ(index.height(), std::size_t{0});
    CHECK(index.find(2500) == nullptr);
}

TEST(bst_height_sequential_vs_shuffled_1000) {
    constexpr std::size_t length = 1'000;
    constexpr std::mt19937::result_type seed = 309;
    std::vector<std::uint64_t> ids;
    MemoryIndex sequential;
    for (std::uint64_t id = 1; id <= length; ++id) {
        ids.push_back(id);
        REQUIRE(sequential.insert({id, "m" + std::to_string(id)}));
    }

    std::mt19937 rng(seed);
    std::shuffle(ids.begin(), ids.end(), rng);
    MemoryIndex shuffled;
    for (std::uint64_t id : ids) {
        REQUIRE(shuffled.insert({id, "m" + std::to_string(id)}));
    }

    const std::size_t sequential_height = sequential.height();
    const std::size_t shuffled_height = shuffled.height();
    CHECK_EQ(sequential.size(), length);
    CHECK_EQ(shuffled.size(), length);
    CHECK_EQ(sequential_height, length);
    CHECK(shuffled_height > 0);
    CHECK(shuffled_height < sequential_height);
    std::cout << "BST height n=" << length << " seed=" << seed
              << " sequential=" << sequential_height
              << " shuffled=" << shuffled_height << '\n';
}

TEST(ctx_rank_age_and_no_trim) {
    const ContextPlan empty = select_context({}, 0, 5);
    CHECK(empty.keep.empty());
    CHECK_EQ(empty.total_tokens, std::size_t{0});
    CHECK(!empty.over_budget);

    const std::vector<ContextItem> items{
        {Role::User, 9, false}, {Role::Assistant, 6, false}, {Role::Tool, 4, false},
        {Role::Tool, 2, false}, {Role::Assistant, 3, false}, {Role::User, 8, false}};
    const auto original = items;
    auto check = [&items](std::size_t budget, const std::vector<std::size_t>& keep, std::size_t tokens) {
        const ContextPlan plan = select_context(items, budget, 0);
        CHECK_EQ(plan.keep, keep);
        CHECK_EQ(plan.total_tokens, tokens);
        CHECK(!plan.over_budget);
    };

    check(45, {0, 1, 2, 3, 4, 5}, 32);
    check(32, {0, 1, 2, 3, 4, 5}, 32);
    check(29, {0, 1, 3, 4, 5}, 28);  // Oldest tool, then stop.
    check(27, {0, 1, 4, 5}, 26);     // Both tools.
    check(25, {0, 4, 5}, 20);        // Oldest assistant next.
    check(19, {0, 5}, 17);           // Both assistants.
    check(16, {5}, 8);               // Oldest user last.
    check(7, {}, 0);

    REQUIRE(items.size() == original.size());
    for (std::size_t index = 0; index < items.size(); ++index) {
        CHECK(items[index].role == original[index].role);
        CHECK_EQ(items[index].tokens, original[index].tokens);
        CHECK_EQ(items[index].pinned, original[index].pinned);
    }
}

TEST(ctx_protection_and_overflow) {
    const std::vector<ContextItem> items{
        {Role::System, 7, false}, {Role::Tool, 9, false}, {Role::Tool, 4, true},
        {Role::User, 8, false}, {Role::Assistant, 6, false}, {Role::Tool, 2, false}};
    const std::vector<std::size_t> all{0, 1, 2, 3, 4, 5};
    const std::vector<std::size_t> protected_items{0, 2, 4, 5};

    const ContextPlan feasible = select_context(items, 27, 2);
    CHECK_EQ(feasible.keep, (std::vector<std::size_t>{0, 2, 3, 4, 5}));
    CHECK_EQ(feasible.total_tokens, std::size_t{27});
    CHECK(!feasible.over_budget);

    const ContextPlan exact = select_context(items, 19, 2);
    CHECK_EQ(exact.keep, protected_items);
    CHECK_EQ(exact.total_tokens, std::size_t{19});
    CHECK(!exact.over_budget);

    const ContextPlan over_budget = select_context(items, 18, 2);
    CHECK_EQ(over_budget.keep, protected_items);
    CHECK_EQ(over_budget.total_tokens, std::size_t{19});
    CHECK(over_budget.over_budget);

    for (std::size_t recent : {items.size(), items.size() + 3}) {
        const ContextPlan all_recent = select_context(items, 35, recent);
        CHECK_EQ(all_recent.keep, all);
        CHECK_EQ(all_recent.total_tokens, std::size_t{36});
        CHECK(all_recent.over_budget);
    }
}

TEST(pol_individual_decisions) {
    using Kind = Decision::Kind;
    auto check = [](Policy& policy, const CommandRequest& req, Kind kind, const std::string& name) {
        const Decision result = policy.evaluate(req);
        CHECK_EQ(result.kind, kind);
        CHECK_EQ(result.policy, name);
        CHECK(!result.reason.empty());
    };

    const CommandRequest listed{"preview", {"report.txt"}, {}};
    const CommandRequest near_match{"preview-more", {"preview"}, {}};
    AllowlistPolicy allowlist({"preview"});
    AllowlistPolicy empty(std::vector<std::string>{});
    check(allowlist, listed, Kind::Allow, "allowlist");
    check(allowlist, near_match, Kind::Deny, "allowlist");
    check(empty, listed, Kind::Deny, "allowlist");

    ArgumentPatternPolicy patterns({"", "preview report", "draft"});
    ArgumentPatternPolicy empty_only({""});
    const CommandRequest substring{"preview", {"notes-draft.txt"}, {}};
    const CommandRequest nonmatch{"preview", {"notes-final.txt"}, {}};
    check(patterns, listed, Kind::Deny, "patterns");
    check(patterns, substring, Kind::Deny, "patterns");
    check(patterns, nonmatch, Kind::Allow, "patterns");
    check(empty_only, listed, Kind::Allow, "patterns");

    ConfirmPolicy confirm({"preview"});
    check(confirm, listed, Kind::Ask, "confirm");
    check(confirm, near_match, Kind::Allow, "confirm");
}

TEST(pol_rate_limit_capacity_and_pruning) {
    using Kind = Decision::Kind;
    ManualClock clock(100);
    RateLimitPolicy none(0, 10.0, clock);
    RateLimitPolicy two(2, 10.0, clock);
    const CommandRequest req{"preview", {}, {}};
    auto check = [&req](RateLimitPolicy& policy, Kind kind, std::size_t tracked) {
        const Decision result = policy.evaluate(req);
        CHECK_EQ(result.kind, kind);
        CHECK_EQ(result.policy, std::string("ratelimit"));
        CHECK(!result.reason.empty());
        CHECK_EQ(policy.tracked(), tracked);
    };

    check(none, Kind::Deny, 0);
    check(none, Kind::Deny, 0);
    check(two, Kind::Allow, 1);
    check(two, Kind::Allow, 2);  // The two accepted requests share t = 100.
    check(two, Kind::Deny, 2);
    clock.advance(9);
    check(two, Kind::Deny, 2);   // t = 109: still inside the window.

    clock.advance(1);
    CHECK_EQ(two.tracked(), std::size_t{2});  // Observation does not prune.
    check(two, Kind::Allow, 1);              // t = 110: both old slots expire.
    check(two, Kind::Allow, 2);
    for (int attempt = 0; attempt < 3; ++attempt) {
        check(two, Kind::Deny, 2);
    }

    clock.advance(50);
    check(two, Kind::Allow, 1);
    check(two, Kind::Allow, 2);
    check(two, Kind::Deny, 2);
    check(none, Kind::Deny, 0);
}

TEST(pol_chain_composition_and_rate_state) {
    using Kind = Decision::Kind;
    const CommandRequest req{"preview", {}, {}};
    auto check = [](const Decision& decision, Kind kind, const std::string& policy) {
        CHECK_EQ(decision.kind, kind);
        CHECK_EQ(decision.policy, policy);
        CHECK(!decision.reason.empty());
    };

    PolicyChain empty;
    CHECK(!empty.add(nullptr));
    CHECK_EQ(empty.size(), std::size_t{0});
    check(empty.evaluate(req), Kind::Deny, "chain");

    PolicyChain allowing;
    REQUIRE(allowing.add(std::make_unique<FixedPolicy>(Kind::Allow, "first_allow")));
    REQUIRE(allowing.add(std::make_unique<FixedPolicy>(Kind::Allow, "second_allow")));
    CHECK_EQ(allowing.size(), std::size_t{2});
    check(allowing.evaluate(req), Kind::Allow, "chain");

    auto nested = std::make_unique<PolicyChain>();
    PolicyChain* nested_view = nested.get();
    REQUIRE(nested->add(std::make_unique<FixedPolicy>(Kind::Ask, "ask_leaf")));
    REQUIRE(nested->add(std::make_unique<FixedPolicy>(Kind::Ask, "second_ask")));
    auto outer_ask = std::make_unique<FixedPolicy>(Kind::Ask, "outer_ask");
    const FixedPolicy* outer_view = outer_ask.get();

    PolicyChain outer;
    REQUIRE(outer.add(std::move(nested)));
    REQUIRE(outer.add(std::move(outer_ask)));
    CHECK(!outer.add(nullptr));
    CHECK_EQ(outer.size(), std::size_t{2});
    CHECK_EQ(nested_view->size(), std::size_t{2});
    const Decision ask = outer.evaluate(req);
    check(ask, Kind::Ask, "ask_leaf");
    CHECK_EQ(ask.reason, std::string("fixed ask"));
    CHECK_EQ(outer_view->calls, 1);

    REQUIRE(nested_view->add(std::make_unique<FixedPolicy>(Kind::Deny, "deny_leaf")));
    auto late = std::make_unique<FixedPolicy>(Kind::Deny, "late_deny");
    const FixedPolicy* late_view = late.get();
    REQUIRE(nested_view->add(std::move(late)));
    const Decision deny = outer.evaluate(req);
    check(deny, Kind::Deny, "deny_leaf");
    CHECK_EQ(deny.reason, std::string("fixed deny"));
    CHECK_EQ(late_view->calls, 0);
    CHECK_EQ(outer_view->calls, 1);
    CHECK_EQ(outer.size(), std::size_t{2});
    CHECK_EQ(nested_view->size(), std::size_t{4});

    ManualClock clock(100);
    PolicyChain stateful;
    const std::vector<std::string> programs{"preview"};
    REQUIRE(stateful.add(std::make_unique<AllowlistPolicy>(programs)));
    REQUIRE(stateful.add(std::make_unique<ConfirmPolicy>(programs)));
    auto limiter = std::make_unique<RateLimitPolicy>(1, 10.0, clock);
    const RateLimitPolicy* limiter_view = limiter.get();
    REQUIRE(stateful.add(std::move(limiter)));

    check(stateful.evaluate({"other", {}, {}}), Kind::Deny, "allowlist");
    CHECK_EQ(limiter_view->tracked(), std::size_t{0});
    check(stateful.evaluate(req), Kind::Ask, "confirm");
    CHECK_EQ(limiter_view->tracked(), std::size_t{1});
    check(stateful.evaluate(req), Kind::Deny, "ratelimit");
    CHECK_EQ(limiter_view->tracked(), std::size_t{1});
}

TEST(graph_chain_and_edge_rules) {
    DepGraph graph;
    REQUIRE(graph.add_node("root"));
    REQUIRE(graph.add_node("z"));
    REQUIRE(graph.add_node("tail"));
    REQUIRE(graph.add_edge("root", "z"));
    REQUIRE(graph.add_edge("z", "tail"));
    CHECK(!graph.add_node("root"));
    CHECK(!graph.add_edge("root", "z"));
    CHECK(!graph.add_edge("absent", "tail"));
    CHECK(!graph.has_node("absent"));
    CHECK(graph.requirements("absent").empty());
    CHECK_EQ(graph.node_count(), std::size_t{3});

    std::vector<std::string> order{"old"};
    std::string error = "unchanged";
    REQUIRE(graph.order_from("root", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"tail", "z", "root"}));
    CHECK_EQ(error, std::string("unchanged"));
    REQUIRE(graph.order_from("tail", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"tail"}));
    CHECK(!graph.order_from("absent", &order, &error));
    CHECK_EQ(error, std::string("unknown: absent"));

    REQUIRE(graph.add_edge("root", "a"));
    CHECK(!graph.has_node("a"));
    CHECK_EQ(graph.node_count(), std::size_t{3});
    CHECK_EQ(graph.requirements("root"), (std::vector<std::string>{"z", "a"}));
    CHECK_EQ(graph.dependents("a"), (std::vector<std::string>{"root"}));
    CHECK(!graph.order_from("root", &order, &error));
    CHECK_EQ(error, std::string("missing: a (required by root)"));
    REQUIRE(graph.add_node("a"));
    CHECK_EQ(graph.node_count(), std::size_t{4});
    CHECK_EQ(graph.dependents("a"), (std::vector<std::string>{"root"}));
    REQUIRE(graph.order_from("root", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"tail", "z", "a", "root"}));
    CHECK_EQ(error, std::string("missing: a (required by root)"));

    constexpr std::size_t chain_size = 5000;
    std::vector<std::string> nodes;
    DepGraph chain;
    for (std::size_t i = 0; i < chain_size; ++i) {
        nodes.push_back("skill" + std::to_string(i));
        REQUIRE(chain.add_node(nodes.back()));
        if (i > 0) REQUIRE(chain.add_edge(nodes[i - 1], nodes[i]));
    }
    REQUIRE(chain.order_from(nodes.front(), &order, &error));
    const std::vector<std::string> expected(nodes.rbegin(), nodes.rend());
    REQUIRE(order == expected);
    std::cout << "graph chain nodes=" << chain_size << " full dependency order verified\n";
}

TEST(graph_exact_errors) {
    std::vector<std::string> order;
    std::string error;
    DepGraph graph;
    for (const std::string name : {"a", "b", "c", "done", "loop", "root", "z"}) {
        REQUIRE(graph.add_node(name));
    }

    REQUIRE(graph.add_edge("loop", "loop"));
    CHECK(!graph.order_from("loop", &order, &error));
    CHECK_EQ(error, std::string("cycle: loop -> loop"));

    REQUIRE(graph.add_edge("a", "done"));
    REQUIRE(graph.add_edge("a", "b"));
    REQUIRE(graph.add_edge("b", "c"));
    REQUIRE(graph.add_edge("c", "a"));
    CHECK(!graph.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));

    REQUIRE(graph.add_edge("root", "z"));
    REQUIRE(graph.add_edge("root", "a"));
    REQUIRE(graph.add_edge("z", "gone"));
    CHECK(!graph.order_from("root", &order, &error));
    CHECK_EQ(error, std::string("missing: gone (required by z)"));
    REQUIRE(graph.add_node("gone"));
    CHECK(!graph.order_from("root", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));

    REQUIRE(graph.order_from("done", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"done"}));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));
    CHECK(!graph.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));
}

TEST(graph_dependents_order) {
    DepGraph graph;
    for (const std::string name : {"root", "a", "b", "c", "z", "shared"}) {
        REQUIRE(graph.add_node(name));
    }
    REQUIRE(graph.add_edge("c", "root"));
    REQUIRE(graph.add_edge("b", "root"));
    REQUIRE(graph.add_edge("z", "b"));
    REQUIRE(graph.add_edge("a", "c"));
    CHECK_EQ(graph.dependents("root"), (std::vector<std::string>{"b", "c", "a", "z"}));

    REQUIRE(graph.add_edge("shared", "z"));
    REQUIRE(graph.add_edge("shared", "a"));
    REQUIRE(graph.add_edge("root", "shared"));
    CHECK_EQ(graph.dependents("root"), (std::vector<std::string>{"b", "c", "a", "z", "shared"}));

    REQUIRE(graph.add_edge("c", "unlisted"));
    CHECK(!graph.has_node("unlisted"));
    CHECK_EQ(graph.dependents("unlisted"), (std::vector<std::string>{"c", "a", "shared", "root", "b", "z"}));
    CHECK(graph.dependents("isolated-unknown").empty());
}

TEST(index_postings_and_search_edges) {
    SkillIndex index;
    index.add(2, "CSV, csv! Report report.");
    index.add(7, "report table");
    index.add(12, "TABLE csv");
    index.add(20, "csv column");
    index.add(30, "...");
    index.add(41, "");

    const auto* csv = index.postings("csv");
    const auto* report = index.postings("report");
    REQUIRE(csv != nullptr);
    REQUIRE(report != nullptr);
    CHECK_EQ(*csv, (std::vector<std::size_t>{2, 12, 20}));
    CHECK_EQ(*report, (std::vector<std::size_t>{2, 7}));
    CHECK_EQ(index.word_count(), std::size_t{4});
    CHECK(index.postings("missing") == nullptr);
    CHECK_EQ(index.word_count(), std::size_t{4});

    const std::string query = "CSV csv, table report";
    CHECK(index.search(query, 0).empty());
    CHECK_EQ(index.search(query, 1), (std::vector<std::size_t>{2}));
    CHECK_EQ(index.search(query, 2), (std::vector<std::size_t>{2, 7}));
    CHECK_EQ(index.search(query, 20), (std::vector<std::size_t>{2, 7, 12, 20}));
    CHECK_EQ(index.search("report table csv", 20), (std::vector<std::size_t>{2, 7, 12, 20}));
    CHECK_EQ(index.search("column, CSV CSV", 10), (std::vector<std::size_t>{20, 2, 12}));
    CHECK(index.search("", 5).empty());
    CHECK(index.search(".,!", 5).empty());
    CHECK(index.search("missing no-match", 5).empty());
    CHECK_EQ(index.word_count(), std::size_t{4});
}

TEST(index_search_vs_linear_100_1000_5000) {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    const std::vector<std::string> formats{"csv", "markdown", "text", "json", "yaml"};
    const std::vector<std::string> actions{"export", "import", "verify", "merge"};
    const std::vector<std::string> queries{
        "csv export", "report table", "group7 archive", "column COLUMN csv", "missingkeyword",
    };
    constexpr std::size_t k = 5;
    constexpr std::size_t repeats = 5;
    const std::size_t query_count = queries.size() * repeats;

    for (std::size_t size : {100, 1000, 5000}) {
        std::vector<std::string> docs;
        docs.reserve(size);
        SkillIndex index;
        for (std::size_t id = 0; id < size; ++id) {
            std::string doc = "report table column " + formats[id % formats.size()] + " " +
                              actions[(id / formats.size()) % actions.size()] + " group" +
                              std::to_string((id / 20) % 32);
            if (id % 11 == 0) doc += " archive summary";
            docs.push_back(std::move(doc));
            index.add(id, docs.back());
        }
        for (const std::string& query : queries) {
            REQUIRE(index.search(query, k) == linear_search(docs, query, k));
        }

        const auto time_queries = [&](const auto& search) {
            std::size_t checksum = 0;
            const auto start = Clock::now();
            for (std::size_t batch = 0; batch < repeats; ++batch) {
                for (const std::string& query : queries) checksum += search(query).size();
            }
            const auto elapsed = Milliseconds(Clock::now() - start);
            return std::make_pair(elapsed.count() / query_count, checksum);
        };
        const auto indexed = time_queries([&](const std::string& query) { return index.search(query, k); });
        const auto linear = time_queries([&](const std::string& query) { return linear_search(docs, query, k); });
        REQUIRE(indexed.second == linear.second);
        std::cout << "index benchmark docs=" << size << " k=" << k << " queries=" << query_count
                  << " indexed=" << indexed.first << " ms/query linear=" << linear.first
                  << " ms/query agree=yes checksum=" << indexed.second << '\n';
    }
}

TEST(graph_catalog_lazy_cache) {
    TempDir fixture;
    write_skill(fixture.path(), "root", "catalogmarker", {"b", "c"}, "rootbodymarker");
    write_skill(fixture.path(), "b", "left dependency", {"d"}, "Left body.");
    write_skill(fixture.path(), "c", "right dependency", {"d"}, "Right body.");
    write_skill(fixture.path(), "d", "shared dependency", {}, "Shared body.");
    SkillCatalog catalog(4);
    const auto scan = catalog.scan(fixture.path());
    REQUIRE(scan.errors.empty());
    CHECK_EQ(scan.loaded, std::size_t{4});
    CHECK_EQ(catalog.body_reads(), std::size_t{0});

    const auto hits = catalog.search("catalogmarker", 5);
    REQUIRE(hits.size() == 1);
    REQUIRE(hits.front() != nullptr);
    CHECK_EQ(hits.front()->name, std::string("root"));
    CHECK(catalog.search("rootbodymarker", 5).empty());
    const auto scan_reads = catalog.body_reads();
    const auto scan_stats = catalog.cache_stats();
    CHECK_EQ(scan_reads, std::size_t{0});
    CHECK_EQ(scan_stats.hits, std::size_t{0});
    CHECK_EQ(scan_stats.misses, std::size_t{0});
    CHECK_EQ(scan_stats.evictions, std::size_t{0});

    const std::string expected = "Loaded 4 skills (dependencies first): d, b, c, root"
                                 "\n\n## d\nShared body.\n\n## b\nLeft body."
                                 "\n\n## c\nRight body.\n\n## root\nrootbodymarker";
    std::string first, error;
    REQUIRE(catalog.load("root", &first, &error));
    CHECK_EQ(first, expected);
    const auto first_reads = catalog.body_reads();
    const auto first_stats = catalog.cache_stats();
    CHECK_EQ(first_reads, scan_reads + 4);
    CHECK_EQ(first_stats.misses, scan_stats.misses + 4);
    CHECK_EQ(first_stats.hits, scan_stats.hits);
    CHECK_EQ(first_stats.evictions, scan_stats.evictions);

    std::string repeated;
    REQUIRE(catalog.load("root", &repeated, &error));
    CHECK_EQ(repeated, first);
    const auto repeated_stats = catalog.cache_stats();
    CHECK_EQ(catalog.body_reads(), first_reads);
    CHECK_EQ(repeated_stats.hits, first_stats.hits + 4);
    CHECK_EQ(repeated_stats.misses, first_stats.misses);
    CHECK_EQ(repeated_stats.evictions, first_stats.evictions);
    std::cout << "catalog cache reads=" << scan_reads << '/' << first_reads << '/'
              << catalog.body_reads() << " misses=" << scan_stats.misses << '/' << first_stats.misses
              << '/' << repeated_stats.misses << " hits=" << scan_stats.hits << '/' << first_stats.hits
              << '/' << repeated_stats.hits << " evictions=" << repeated_stats.evictions << '\n';
}

TEST(ctx_harness_pins_and_full_transcript) {
    TempDir fixture;
    const auto skills_dir = fixture.path() / "skills";
    const std::string body = "Ultramarine lantern rule.\nKeep the exact second line.";
    write_skill(skills_dir, "lantern", "A distinctive tool fixture", {}, body);
    SkillCatalog catalog;
    const auto scan = catalog.scan(skills_dir);
    REQUIRE(scan.errors.empty());
    REQUIRE(scan.loaded == 1);

    ToolRegistry registry;
    REQUIRE(registry.add(std::make_unique<LoadSkillTool>()));
    ToolContext tools{Workspace(fixture.path())};
    tools.skills = &catalog;

    const std::string system = "Protected system briefing.";
    const std::vector<std::string> user{"Read the lantern instructions.", "Discuss the earlier example.", "Finish the distinctive session."};
    const std::vector<std::string> replies{
        "I will load the requested skill. " + call("load1", "load_skill", R"({"name":"lantern"})"),
        "Acknowledged the full rule.", "An eligible earlier reply.",
        "Final response." + std::string(kEndSentinel),
    };

    const std::string payload = "Loaded 1 skill (dependencies first): lantern\n\n## lantern\n" + body;
    JsonValue expected_result = JsonValue::object();
    expected_result.set("id", JsonValue::string("load1"));
    expected_result.set("ok", JsonValue::boolean(true));
    expected_result.set("content", JsonValue::string(payload));
    const std::string tool_message = "<|tool_result|>" + expected_result.dump() + "<|/tool_result|>";

    HarnessConfig config;
    config.system_message = system;
    config.keep_recent = 2;
    config.context_budget = count_tokens(system) + count_tokens(tool_message) +
                            count_tokens(user.back()) + count_tokens(replies.back());
    Harness harness(std::make_unique<ListModel>(replies), config, &registry, &tools);
    LinesInput input(user);
    StringOutput output;
    REQUIRE(harness.run(input, output).kind == StopReason::Kind::Sentinel);

    const std::vector<Message> expected{
        {Role::System, system}, {Role::User, user[0]}, {Role::Assistant, replies[0]},
        {Role::Tool, tool_message}, {Role::Assistant, replies[1]}, {Role::User, user[1]},
        {Role::Assistant, replies[2]}, {Role::User, user[2]}, {Role::Assistant, replies[3]},
    };
    const auto compare = [](const Message& actual, const Message& wanted) {
        CHECK_EQ(actual.role(), wanted.role());
        CHECK_EQ(actual.content(), wanted.content());
    };
    const Conversation& full = harness.conversation();
    REQUIRE(full.size() == expected.size());
    const auto result = result_json(full.at(3));
    REQUIRE(field(result, "ok").as_bool());
    CHECK_EQ(field(result, "content").as_string(), payload);
    std::size_t full_tokens = 0;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        compare(full.at(i), expected[i]);
        full_tokens += count_tokens(full.at(i).content());
    }
    CHECK(full_tokens > config.context_budget);

    // The exact budget fits the system, old pinned result, and two recent messages.
    const Conversation selected = harness.context_for_model();
    const std::vector<std::size_t> kept{0, 3, expected.size() - 2, expected.size() - 1};
    REQUIRE(selected.size() == kept.size());
    REQUIRE(selected.size() < full.size());
    for (std::size_t i = 0; i < kept.size(); ++i) compare(selected.at(i), expected[kept[i]]);

    REQUIRE(full.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) compare(full.at(i), expected[i]);
    const auto save_path = (fixture.path() / "session.txt").string();
    REQUIRE(save_transcript(full, save_path));
    Conversation reloaded;
    std::string error;
    REQUIRE(load_transcript(save_path, &reloaded, &error));
    REQUIRE(reloaded.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) compare(reloaded.at(i), expected[i]);
    std::cout << "harness context kept=" << selected.size() << '/' << full.size()
              << " budget=" << config.context_budget << " full_tokens=" << full_tokens
              << " pinned_load=verified transcript_round_trip=" << reloaded.size() << '\n';
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }
