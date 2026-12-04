// src/memory/memory_index.cpp — Memory records in an unbalanced BST.

#include "memory/memory_index.h"

#include <algorithm>
#include <utility>

MemoryIndex::~MemoryIndex() { clear(); }

bool MemoryIndex::insert(MemoryRecord rec) {
    Node* parent = nullptr;
    Node* node = root_;
    while (node != nullptr) {
        if (rec.id == node->rec.id) return false;
        parent = node;
        node = rec.id < node->rec.id ? node->left : node->right;
    }

    Node* added = new Node{std::move(rec)};
    if (parent == nullptr) {
        root_ = added;
    } else if (added->rec.id < parent->rec.id) {
        parent->left = added;
    } else {
        parent->right = added;
    }
    ++count_;
    return true;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* node = root_;
    while (node != nullptr) {
        if (node->rec.id == id) return &node->rec;
        node = id < node->rec.id ? node->left : node->right;
    }
    return nullptr;
}

bool MemoryIndex::remove(std::uint64_t id) {
    Node* parent = nullptr;
    Node* node = root_;
    while (node != nullptr && id != node->rec.id) {
        parent = node;
        node = id < node->rec.id ? node->left : node->right;
    }
    if (node == nullptr) return false;

    if (node->left != nullptr && node->right != nullptr) {
        Node* successor_parent = node;
        Node* successor = node->right;
        while (successor->left != nullptr) {
            successor_parent = successor;
            successor = successor->left;
        }
        // Copy the successor's record before changing the stored ID.
        MemoryRecord replacement = successor->rec;
        node->rec = std::move(replacement);
        parent = successor_parent;
        node = successor;
    }

    Node* child = node->left != nullptr ? node->left : node->right;
    if (parent == nullptr) {
        root_ = child;
    } else if (parent->left == node) {
        parent->left = child;
    } else {
        parent->right = child;
    }
    delete node;
    --count_;
    return true;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    return height_of(root_);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    in_order(root_, fn);
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}

void MemoryIndex::destroy(Node* node) {
    if (node == nullptr) return;
    destroy(node->left);
    destroy(node->right);
    delete node;
}

std::size_t MemoryIndex::height_of(const Node* node) {
    if (node == nullptr) return 0;
    return 1 + std::max(height_of(node->left), height_of(node->right));
}

void MemoryIndex::in_order(const Node* node, const std::function<void(const MemoryRecord&)>& fn) {
    if (node == nullptr) return;
    in_order(node->left, fn);
    fn(node->rec);
    in_order(node->right, fn);
}
