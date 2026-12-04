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

    requirements.push_back(to);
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

    std::unordered_map<std::string, Mark> marks;
    std::vector<std::string> path;
    std::vector<std::string> order;
    if (!visit_requirements(root, marks, path, order, error)) return false;
    *out = std::move(order);
    return true;
}

bool DepGraph::visit_requirements(const std::string& node,
                                  std::unordered_map<std::string, Mark>& marks,
                                  std::vector<std::string>& path,
                                  std::vector<std::string>& order,
                                  std::string* error) const {
    marks.emplace(node, Mark::Gray);
    path.push_back(node);
    for (const std::string& required : requirements(node)) {
        if (!has_node(required)) {
            *error = "missing: " + required + " (required by " + node + ")";
            return false;
        }

        // A name with no mark is white.
        const auto mark = marks.find(required);
        if (mark == marks.end()) {
            if (!visit_requirements(required, marks, path, order, error)) return false;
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
    marks.at(node) = Mark::Black;
    order.push_back(node);
    return true;
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    // Build reverse edges for this search, including requirements on missing skills.
    std::unordered_map<std::string, std::vector<std::string>> required_by;
    for (const auto& [dependent, requirements] : requires_) {
        for (const std::string& required : requirements) {
            required_by[required].push_back(dependent);
        }
    }

    std::unordered_set<std::string> visited{name};
    std::vector<std::string> frontier{name};
    std::vector<std::string> result;
    while (!frontier.empty()) {
        std::vector<std::string> next;
        for (const std::string& current : frontier) {
            const auto parents = required_by.find(current);
            if (parents == required_by.end()) continue;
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
