// src/memory/context_builder.cpp — Select messages for the model's context.

#include "memory/context_builder.h"
#include "util/min_heap.h"

#include <algorithm>
#include <utility>

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    ContextPlan plan;
    for (const ContextItem& item : items) {
        plan.total_tokens += item.tokens;
    }
    if (plan.total_tokens <= budget) {
        plan.keep.reserve(items.size());
        for (std::size_t index = 0; index < items.size(); ++index) {
            plan.keep.push_back(index);
        }
        return plan;
    }

    const std::size_t recent_start = items.size() - std::min(keep_recent, items.size());
    MinHeap<std::pair<int, std::size_t>> candidates;
    for (std::size_t index = 0; index < recent_start; ++index) {
        const ContextItem& item = items[index];
        if (item.role != Role::System && !item.pinned) {
            candidates.push({drop_rank(item.role), index});
        }
    }

    std::vector<bool> keep(items.size(), true);
    while (plan.total_tokens > budget && !candidates.empty()) {
        const std::size_t index = candidates.pop().second;
        keep[index] = false;
        plan.total_tokens -= items[index].tokens;
    }

    for (std::size_t index = 0; index < items.size(); ++index) {
        if (keep[index]) plan.keep.push_back(index);
    }
    plan.over_budget = plan.total_tokens > budget;
    return plan;
}
