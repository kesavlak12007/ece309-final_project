// include/util/min_heap.h
//
// A binary min-heap stored in a vector, plus bounded top-k selection.
// The heap keeps the element that comes first under Less at its root.

#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

template <typename T, typename Less = std::less<T>>
class MinHeap {
public:
    explicit MinHeap(Less less = Less()) : less_(std::move(less)) {}

    // Adds value. O(log n).
    void push(T value) {
        data_.push_back(std::move(value));
        sift_up(data_.size() - 1);
    }

    // The smallest element. Throws std::out_of_range if empty. O(1).
    const T& top() const {
        if (empty()) throw std::out_of_range("MinHeap::top on an empty heap");
        return data_.front();
    }

    // Removes and returns the smallest element. Throws std::out_of_range if
    // empty. O(log n).
    T pop() {
        if (empty()) throw std::out_of_range("MinHeap::pop on an empty heap");

        T result = std::move(data_.front());
        if (data_.size() == 1) {
            data_.pop_back();
        } else {
            data_.front() = std::move(data_.back());
            data_.pop_back();
            sift_down(0);
        }
        return result;
    }

    std::size_t size() const noexcept { return data_.size(); }
    bool        empty() const noexcept { return data_.empty(); }
    void        clear() noexcept { data_.clear(); }

private:
    // Children of index i are 2i+1 and 2i+2; its parent is (i-1)/2.
    void sift_up(std::size_t index) {
        while (index > 0) {
            const std::size_t parent = (index - 1) / 2;
            if (!less_(data_[index], data_[parent])) break;
            std::swap(data_[index], data_[parent]);
            index = parent;
        }
    }

    void sift_down(std::size_t index) {
        // Only the indices before size / 2 have a left child.
        while (index < data_.size() / 2) {
            std::size_t child = 2 * index + 1;
            const std::size_t right = child + 1;
            if (right < data_.size() && less_(data_[right], data_[child])) {
                child = right;
            }
            if (!less_(data_[child], data_[index])) break;
            std::swap(data_[index], data_[child]);
            index = child;
        }
    }

    std::vector<T> data_;
    Less           less_;
};

// Returns the k LARGEST items of `items` (by `less`), largest first.
//   * k == 0 or items empty -> empty result
//   * k >= items.size()     -> every item, largest first
// Must keep a MinHeap of at most k items (the k largest seen so far, with
// the smallest of them on top), so it runs in O(n log k) time and O(k) extra
// space. Items that compare equal may come out in any order.
template <typename T, typename Less = std::less<T>>
std::vector<T> top_k(const std::vector<T>& items, std::size_t k, Less less = Less()) {
    if (k == 0 || items.empty()) return {};

    MinHeap<T, Less> heap(less);
    for (const T& item : items) {
        if (heap.size() < k) {
            heap.push(item);
        } else if (less(heap.top(), item)) {
            heap.pop();
            heap.push(item);
        }
    }

    std::vector<T> result;
    result.reserve(heap.size());
    while (!heap.empty()) result.push_back(heap.pop());
    std::reverse(result.begin(), result.end());
    return result;
}
