// src/skills/skill_index.cpp — Inverted index for skill metadata. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <utility>

void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    const auto words = unique_tokens(text);
    auto word = words.begin();
    try {
        for (; word != words.end(); ++word) {
            postings_[*word].push_back(doc_id);
        }
    } catch (...) {
        // An allocation failure must leave the index as it was before this document.
        const auto incomplete = postings_.find(*word);
        if (incomplete != postings_.end() && incomplete->second.empty()) {
            postings_.erase(incomplete);
        }
        for (auto added = words.begin(); added != word; ++added) {
            const auto posting = postings_.find(*added);
            posting->second.pop_back();
            if (posting->second.empty()) postings_.erase(posting);
        }
        throw;
    }
}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    const auto posting = postings_.find(std::string(word));
    return posting == postings_.end() ? nullptr : &posting->second;
}

std::size_t SkillIndex::word_count() const noexcept {
    return postings_.size();
}

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    if (k == 0) return {};

    std::unordered_map<std::size_t, std::size_t> scores;
    for (const std::string& word : unique_tokens(query)) {
        const auto posting = postings_.find(word);
        if (posting == postings_.end()) continue;
        for (std::size_t doc_id : posting->second) ++scores[doc_id];
    }

    std::vector<std::pair<std::size_t, std::size_t>> candidates;
    candidates.reserve(scores.size());
    for (const auto& [doc_id, score] : scores) candidates.emplace_back(score, doc_id);

    const auto worse = [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first < b.first;
        return a.second > b.second;
    };
    const auto best = top_k(candidates, k, worse);
    std::vector<std::size_t> result;
    result.reserve(best.size());
    for (const auto& hit : best) result.push_back(hit.second);
    return result;
}
