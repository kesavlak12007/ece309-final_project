// src/policy/policy_chain.cpp — Composite command policy.

#include "policy/policy_chain.h"

#include <optional>
#include <utility>

bool PolicyChain::add(std::unique_ptr<Policy> child) {
    if (!child) return false;
    children_.push_back(std::move(child));
    return true;
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

Decision PolicyChain::evaluate(const CommandRequest& req) {
    if (children_.empty()) {
        return Decision::deny("no command policies are configured", name());
    }

    std::optional<Decision> first_ask;
    for (const auto& child : children_) {
        Decision decision = child->evaluate(req);
        if (decision.kind == Decision::Kind::Deny) return decision;
        if (decision.kind == Decision::Kind::Ask && !first_ask) {
            first_ask = std::move(decision);
        }
    }
    if (first_ask) return std::move(*first_ask);
    return Decision::allow("all policies allowed the request", name());
}
