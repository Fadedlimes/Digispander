#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <vector>

namespace expander {

// Single-producer / single-consumer lock-free ring buffer.
//
// * Capacity is rounded up to a power of two (minimum 2) and the backing
//   std::vector<T> is allocated once in the constructor -- push()/pop() never
//   allocate, lock, or block.
// * Strict SPSC ordering: the producer thread only advances writeIdx_, the
//   consumer thread only advances readIdx_.  A slot is published with a
//   release-store on writeIdx_ and observed with an acquire-load; the mirror
//   image is used for readIdx_.
// * One slot is always kept empty so "full" and "empty" are distinguishable
//   without a separate counter; usable capacity is therefore capacity()-1.
// * clear() resets both indices and must only be called when the producer is
//   inactive (or from the consumer thread with the producer stopped).
template <typename T>
class SpscRingBuffer {
    static_assert(std::is_trivially_copyable_v<T>,
                  "SpscRingBuffer<T> requires a trivially copyable T");

public:
    explicit SpscRingBuffer(size_t capacity)
        : buf_(roundUpPow2(capacity)), mask_(buf_.size() - 1) {}

    SpscRingBuffer(const SpscRingBuffer&) = delete;
    SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;

    size_t capacity() const { return buf_.size(); }

    size_t availableToRead() const {
        const size_t w = writeIdx_.load(std::memory_order_acquire);
        const size_t r = readIdx_.load(std::memory_order_relaxed);
        return w - r;
    }

    size_t availableToWrite() const {
        const size_t r = readIdx_.load(std::memory_order_acquire);
        const size_t w = writeIdx_.load(std::memory_order_relaxed);
        return mask_ - (w - r);
    }

    // Pushes up to `count` items, copying at most two contiguous spans.
    // Returns the number of items actually pushed (never blocks).
    size_t push(const T* src, size_t count) {
        if (src == nullptr || count == 0) return 0;
        const size_t r = readIdx_.load(std::memory_order_acquire);
        const size_t w = writeIdx_.load(std::memory_order_relaxed);
        const size_t free = mask_ - (w - r);
        const size_t n = std::min(count, free);
        if (n == 0) return 0;

        const size_t first = std::min(n, buf_.size() - (w & mask_));
        std::memcpy(buf_.data() + (w & mask_), src, first * sizeof(T));
        if (first < n) {
            std::memcpy(buf_.data(), src + first, (n - first) * sizeof(T));
        }
        writeIdx_.store(w + n, std::memory_order_release);
        return n;
    }

    bool pushOne(const T& item) {
        const size_t r = readIdx_.load(std::memory_order_acquire);
        const size_t w = writeIdx_.load(std::memory_order_relaxed);
        if (mask_ - (w - r) == 0) return false;
        buf_[w & mask_] = item;
        writeIdx_.store(w + 1, std::memory_order_release);
        return true;
    }

    // Pops up to `maxCount` items, copying at most two contiguous spans.
    // Returns the number of items actually popped (never blocks).
    size_t pop(T* dst, size_t maxCount) {
        if (dst == nullptr || maxCount == 0) return 0;
        const size_t w = writeIdx_.load(std::memory_order_acquire);
        const size_t r = readIdx_.load(std::memory_order_relaxed);
        const size_t n = std::min(maxCount, w - r);
        if (n == 0) return 0;

        const size_t first = std::min(n, buf_.size() - (r & mask_));
        std::memcpy(dst, buf_.data() + (r & mask_), first * sizeof(T));
        if (first < n) {
            std::memcpy(dst + first, buf_.data(), (n - first) * sizeof(T));
        }
        readIdx_.store(r + n, std::memory_order_release);
        return n;
    }

    bool popOne(T& item) {
        const size_t w = writeIdx_.load(std::memory_order_acquire);
        const size_t r = readIdx_.load(std::memory_order_relaxed);
        if (w == r) return false;
        item = buf_[r & mask_];
        readIdx_.store(r + 1, std::memory_order_release);
        return true;
    }

    void clear() {
        writeIdx_.store(0, std::memory_order_relaxed);
        readIdx_.store(0, std::memory_order_relaxed);
    }

private:
    static size_t roundUpPow2(size_t n) {
        if (n < 2) n = 2;
        size_t p = 1;
        while (p < n) p <<= 1;
        return p;
    }

    std::vector<T> buf_;
    std::atomic<size_t> writeIdx_{0};
    std::atomic<size_t> readIdx_{0};
    size_t mask_ = 0;
};

}  // namespace expander