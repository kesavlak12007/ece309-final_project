// src/policy/policies.cpp — Concrete command policies.

#include "policy/policies.h"

#include <utility>

AllowlistPolicy::AllowlistPolicy(const std::vector<std::string>& programs)
    : programs_(programs.begin(), programs.end()) {}

Decision AllowlistPolicy::evaluate(const CommandRequest& req) {
    if (programs_.find(req.program) == programs_.end()) {
        return Decision::deny("'" + req.program + "' is not on the allowlist", name());
    }
    return Decision::allow("'" + req.program + "' is on the allowlist", name());
}

ArgumentPatternPolicy::ArgumentPatternPolicy(std::vector<std::string> patterns)
    : patterns_(std::move(patterns)) {}

Decision ArgumentPatternPolicy::evaluate(const CommandRequest& req) {
    const std::string line = req.command_line();
    for (const std::string& pattern : patterns_) {
        if (!pattern.empty() && line.find(pattern) != std::string::npos) {
            return Decision::deny("command line contains blocked pattern '" + pattern + "'", name());
        }
    }
    return Decision::allow("no blocked pattern found", name());
}

ConfirmPolicy::ConfirmPolicy(const std::vector<std::string>& programs)
    : programs_(programs.begin(), programs.end()) {}

Decision ConfirmPolicy::evaluate(const CommandRequest& req) {
    if (programs_.find(req.program) != programs_.end()) {
        return Decision::ask("'" + req.program + "' requires confirmation", name());
    }
    return Decision::allow("confirmation is not required for this program", name());
}

RateLimitPolicy::RateLimitPolicy(std::size_t max_commands, double window_seconds, const Clock& clock)
    : max_(max_commands), window_(window_seconds), clock_(clock) {}

Decision RateLimitPolicy::evaluate(const CommandRequest&) {
    const double now = clock_.now_seconds();
    while (!times_.empty() && now - times_.front() >= window_) {
        times_.pop();
    }
    if (times_.size() >= max_) {
        return Decision::deny("rate limit reached (" + std::to_string(max_) +
                              " commands per window)", name());
    }

    Decision allowed = Decision::allow("rate limit slot available", name());
    times_.push(now);
    return allowed;
}

std::size_t RateLimitPolicy::tracked() const noexcept { return times_.size(); }
