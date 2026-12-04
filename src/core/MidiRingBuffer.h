#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

#include "Module.h"

namespace expander {

class MidiRingBuffer {
public:
    explicit MidiRingBuffer(size_t capacity = 4096) : buf_(roundUp(capacity)), mask_(buf_.size() - 1) {
        clear();
    }

    bool push(const MidiEvent& e) {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t next = (head + 1) & mask_;
        if (next == tail_.load(std::memory_order_acquire)) {
            return false;
        }
        buf_[head] = e;
        head_.store(next, std::memory_order_release);
        return true;
    }

    int pop(MidiEvent* out, int max) {
        int count = 0;
        size_t tail = tail_.load(std::memory_order_relaxed);
        while (count < max) {
            const size_t head = head_.load(std::memory_order_acquire);
            if (tail == head) {
                break;
            }
            out[count++] = buf_[tail];
            tail = (tail + 1) & mask_;
        }
        tail_.store(tail, std::memory_order_release);
        return count;
    }

    void clear() {
        head_.store(0, std::memory_order_relaxed);
        tail_.store(0, std::memory_order_relaxed);
    }

private:
    static size_t roundUp(size_t n) {
        size_t p = 1;
        while (p < n) {
            p <<= 1;
        }
        return p;
    }

    std::vector<MidiEvent> buf_;
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
    size_t mask_ = 0;
};

}  // namespace expander