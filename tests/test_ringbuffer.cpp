#include "test_util.h"

#include <vector>

#include "SpscRingBuffer.h"

using namespace expander;

TEST(spsc_capacity_rounds_up_to_pow2_min2) {
    SpscRingBuffer<int> a(1);
    CHECK(a.capacity() == 2);
    SpscRingBuffer<int> b(2);
    CHECK(b.capacity() == 2);
    SpscRingBuffer<int> c(3);
    CHECK(c.capacity() == 4);
    SpscRingBuffer<int> d(100);
    CHECK(d.capacity() == 128);
    SpscRingBuffer<int> e(1024);
    CHECK(e.capacity() == 1024);
}

TEST(spsc_empty_when_constructed) {
    SpscRingBuffer<int> r(8);
    CHECK(r.availableToRead() == 0);
    CHECK(r.availableToWrite() == 7);  // one slot kept empty
    int out = 0;
    CHECK(!r.popOne(out));
    int dummy[1] = {0};
    CHECK(r.push(dummy, 1) == 1);
    CHECK(r.availableToRead() == 1);
}

TEST(spsc_fill_to_capacity_then_partial_push) {
    SpscRingBuffer<int> r(4);  // usable capacity 3
    int in[3] = {10, 20, 30};
    CHECK(r.push(in, 3) == 3);
    CHECK(r.availableToRead() == 3);
    CHECK(r.availableToWrite() == 0);
    int more[2] = {40, 50};
    CHECK(r.push(more, 2) == 0);  // full, nothing pushed

    int out[2] = {0, 0};
    CHECK(r.pop(out, 2) == 2);
    CHECK(out[0] == 10 && out[1] == 20);
    CHECK(r.availableToWrite() == 2);

    // Now exactly 2 slots free: partial push of a 3-item request.
    int in2[3] = {60, 70, 80};
    CHECK(r.push(in2, 3) == 2);
    CHECK(r.availableToRead() == 3);  // 30 remains + 60,70
    int all[4] = {0, 0, 0, 0};
    CHECK(r.pop(all, 4) == 3);
    CHECK(all[0] == 30 && all[1] == 60 && all[2] == 70);
    CHECK(r.availableToRead() == 0);
}

TEST(spsc_pop_partial_when_empty) {
    SpscRingBuffer<int> r(8);
    int in[2] = {5, 6};
    CHECK(r.push(in, 2) == 2);
    int out[8] = {0};
    CHECK(r.pop(out, 8) == 2);  // asks for more than available
    CHECK(out[0] == 5 && out[1] == 6);
    CHECK(r.availableToRead() == 0);
}

TEST(spsc_fifo_integrity_across_wraparound) {
    SpscRingBuffer<int> r(8);  // usable 7 -> forces frequent wrap
    std::vector<int> model;
    int next = 0;
    for (int round = 0; round < 2000; ++round) {
        int batch[5];
        for (int i = 0; i < 5; ++i) batch[i] = next++;
        const size_t pushed = r.push(batch, 5);
        for (size_t i = 0; i < pushed; ++i) model.push_back(batch[i]);

        int out[3] = {0, 0, 0};
        const size_t got = r.pop(out, 3);
        for (size_t i = 0; i < got; ++i) CHECK(out[i] == model[i]);
        model.erase(model.begin(), model.begin() + static_cast<std::ptrdiff_t>(got));
    }
    int out[64];
    size_t got = 0;
    while ((got = r.pop(out, 64)) > 0) {
        for (size_t i = 0; i < got; ++i) CHECK(out[i] == model[i]);
        model.erase(model.begin(), model.begin() + static_cast<std::ptrdiff_t>(got));
    }
    CHECK(model.empty());
}

TEST(spsc_push_one_pop_one_wraparound) {
    SpscRingBuffer<int> r(4);  // usable 3
    int next = 0;
    for (int i = 0; i < 500; ++i) {
        CHECK(r.pushOne(next));
        ++next;
        int v = -1;
        CHECK(r.popOne(v));
        CHECK(v == next - 1);
    }
    int v = -1;
    CHECK(!r.popOne(v));  // empty at the end
}

TEST(spsc_clear_resets_indices) {
    SpscRingBuffer<int> r(8);
    int in[3] = {1, 2, 3};
    CHECK(r.push(in, 3) == 3);
    r.clear();
    CHECK(r.availableToRead() == 0);
    CHECK(r.availableToWrite() == 7);
}