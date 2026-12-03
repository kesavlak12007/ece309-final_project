// src/memory/memory_index.cpp — Memory records in an unbalanced BST.

#include "memory/memory_index.h"

#include <algorithm>
#include <utility>

MemoryIndex::~MemoryIndex() { clear(); }

bool MemoryIndex::insert(MemoryRecord rec) {
    Node** link = find_link(rec.id);
    if (*link != nullptr) return false;

    *link = new Node{std::move(rec)};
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
    Node** link = find_link(id);
    Node* node = *link;
    if (node == nullptr) return false;

    if (node->left != nullptr && node->right != nullptr) {
        Node** successor = &node->right;
        while ((*successor)->left != nullptr) {
            successor = &(*successor)->left;
        }
        // Copy before changing the stored ID. The successor has no left
        // child, so the same splice below also preserves its right child.
        MemoryRecord replacement = (*successor)->rec;
        node->rec = std::move(replacement);
        link = successor;
        node = *link;
    }

    *link = node->left != nullptr ? node->left : node->right;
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

MemoryIndex::Node** MemoryIndex::find_link(std::uint64_t id) {
    Node** link = &root_;
    while (*link != nullptr && (*link)->rec.id != id) {
        Node* node = *link;
        link = id < node->rec.id ? &node->left : &node->right;
    }
    return link;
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
