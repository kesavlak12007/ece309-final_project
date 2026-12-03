// src/skills/dep_graph.cpp — Dependency graph traversal. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

bool DepGraph::add_node(const std::string& name) {
    return requires_.try_emplace(name).second;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    const auto source = requires_.find(from);
    if (source == requires_.end()) return false;

    auto& requirements = source->second;
    if (std::find(requirements.begin(), requirements.end(), to) != requirements.end()) {
        return false;
    }

    const auto [reverse, inserted] = required_by_.try_emplace(to);
    auto& dependents = reverse->second;
    const std::size_t previous_size = dependents.size();
    try {
        dependents.push_back(from);
        requirements.push_back(to);
    } catch (...) {
        if (dependents.size() != previous_size) dependents.pop_back();
        if (inserted) required_by_.erase(reverse);
        throw;
    }
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept {
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    static const std::vector<std::string> empty;
    const auto node = requires_.find(name);
    return node == requires_.end() ? empty : node->second;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    if (!has_node(root)) {
        *error = "unknown: " + root;
        return false;
    }

    // Names absent from marks are white.
    enum class Mark { Gray, Black };
    std::unordered_map<std::string, Mark> marks;
    std::vector<std::string> path;
    std::vector<std::string> order;
    const auto visit = [&](const auto& self, const std::string& node) -> bool {
        marks.emplace(node, Mark::Gray);
        path.push_back(node);
        for (const std::string& required : requirements(node)) {
            if (!has_node(required)) {
                *error = "missing: " + required + " (required by " + node + ")";
                return false;
            }

            const auto mark = marks.find(required);
            if (mark == marks.end()) {
                if (!self(self, required)) return false;
            } else if (mark->second == Mark::Gray) {
                *error = "cycle: ";
                for (auto ancestor = std::find(path.begin(), path.end(), required);
                     ancestor != path.end(); ++ancestor) {
                    *error += *ancestor + " -> ";
                }
                *error += required;
                return false;
            }
        }
        path.pop_back();
        marks.find(node)->second = Mark::Black;
        order.push_back(node);
        return true;
    };

    if (!visit(visit, root)) return false;
    *out = std::move(order);
    return true;
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    std::unordered_set<std::string> visited{name};
    std::vector<std::string> frontier{name};
    std::vector<std::string> result;
    while (!frontier.empty()) {
        std::vector<std::string> next;
        for (const std::string& current : frontier) {
            const auto parents = required_by_.find(current);
            if (parents == required_by_.end()) continue;
            for (const std::string& dependent : parents->second) {
                if (visited.insert(dependent).second) next.push_back(dependent);
            }
        }
        std::sort(next.begin(), next.end());
        result.insert(result.end(), next.begin(), next.end());
        frontier = std::move(next);
    }
    return result;
}
