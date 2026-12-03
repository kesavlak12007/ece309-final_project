// include/util/lru_cache.h
//
// A fixed-capacity cache that evicts the Least Recently Used entry.
// The cache owns the doubly linked nodes. The hash map finds those nodes
// by key, and the list orders them from the most to the least recent use.

#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

template <typename Key, typename Value, typename Hash = std::hash<Key>>
class LruCache {
public:
    struct Stats {
        std::size_t hits = 0;        // get() found the key
        std::size_t misses = 0;      // get() did not find the key
        std::size_t evictions = 0;   // put() removed the LRU entry to make room
    };

    // A cache holding at most `capacity` entries. Capacity 0 is legal: such a
    // cache never stores anything (every get() is a miss).
    explicit LruCache(std::size_t capacity) : capacity_(capacity) {}

    // Frees every node.
    ~LruCache() { clear(); }

    // Copying a cache of raw-pointer nodes is not needed; forbid it.
    LruCache(const LruCache&) = delete;
    LruCache& operator=(const LruCache&) = delete;

    // Hit: marks the entry most recently used, counts a hit, and returns a
    //      pointer to its value (valid until the next put/erase/clear).
    // Miss: counts a miss and returns nullptr.
    const Value* get(const Key& key) {
        const auto it = map_.find(key);
        if (it == map_.end()) {
            ++stats_.misses;
            return nullptr;
        }

        Node* node = it->second;
        ++stats_.hits;
        move_to_front(node);
        return std::addressof(node->value);
    }

    // Key present: replaces its value and marks it most recently used (no
    //   eviction, no hit/miss counted).
    // Key absent: if the cache is full, evicts the least recently used entry
    //   (counting one eviction), then inserts the new entry as most recently
    //   used. With capacity 0, does nothing.
    void put(const Key& key, Value value) {
        if (capacity_ == 0) return;

        const auto it = map_.find(key);
        if (it != map_.end()) {
            Node* node = it->second;
            node->value = std::move(value);
            move_to_front(node);
            return;
        }

        // Keep the new node guarded until its map entry has been inserted.
        std::unique_ptr<Node> node(new Node{key, std::move(value), nullptr, nullptr});
        if (map_.size() == capacity_) {
            Node* victim = tail_;
            map_.erase(victim->key);
            unlink(victim);
            delete victim;
            ++stats_.evictions;
        }

        map_.emplace(node->key, node.get());
        push_front(node.release());
    }

    // True if the key is cached. Does NOT change recency or stats.
    bool contains(const Key& key) const {
        return map_.find(key) != map_.end();
    }

    // Removes the key if present (not an eviction). Returns whether it was.
    bool erase(const Key& key) {
        const auto it = map_.find(key);
        if (it == map_.end()) return false;

        Node* node = it->second;
        map_.erase(it);
        unlink(node);
        delete node;
        return true;
    }

    // Removes every entry. Stats are kept.
    void clear() {
        map_.clear();
        while (head_ != nullptr) {
            Node* next = head_->next;
            delete head_;
            head_ = next;
        }
        tail_ = nullptr;
    }

    std::size_t size() const noexcept { return map_.size(); }
    std::size_t capacity() const noexcept { return capacity_; }
    Stats       stats() const noexcept { return stats_; }

    // Keys from most to least recently used, by walking the list from head_.
    // Used by the tests to check your recency order.
    std::vector<Key> keys_mru_to_lru() const {
        std::vector<Key> out;
        for (Node* n = head_; n != nullptr; n = n->next) out.push_back(n->key);
        return out;
    }

private:
    struct Node {
        Key   key;
        Value value;
        Node* prev;
        Node* next;
    };

    void unlink(Node* node) noexcept {
        if (node->prev != nullptr) {
            node->prev->next = node->next;
        } else {
            head_ = node->next;
        }

        if (node->next != nullptr) {
            node->next->prev = node->prev;
        } else {
            tail_ = node->prev;
        }
    }

    void push_front(Node* node) noexcept {
        node->prev = nullptr;
        node->next = head_;
        if (head_ != nullptr) {
            head_->prev = node;
        } else {
            tail_ = node;
        }
        head_ = node;
    }

    void move_to_front(Node* node) noexcept {
        if (node == head_) return;
        unlink(node);
        push_front(node);
    }

    std::unordered_map<Key, Node*, Hash> map_;
    Node*       head_ = nullptr;
    Node*       tail_ = nullptr;
    std::size_t capacity_;
    Stats       stats_;
};
