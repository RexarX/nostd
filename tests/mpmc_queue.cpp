#include <nostd/mpmc_queue.hpp>

#include <nostd/atomic.hpp>
#include <nostd/process.hpp>
#include <nostd/thread.hpp>
#include <nostd/types.hpp>

#include "check.hpp"
#include "concurrent_queue.hpp"

using namespace nostd;

namespace {

constexpr usize WORKERS  = 4;
constexpr u32 PER_WORKER = 8000;
constexpr u32 TOTAL      = PER_WORKER * WORKERS;

template <usize N>
struct Transfer {
    MPMC_Queue<u32, N> queue;
    u32 seen[TOTAL] = {};
    u32 produced    = 0;
    u32 consumed    = 0;
};

template <usize N>
void produce(void *data) noexcept {
    auto *test      = static_cast<Transfer<N> *>(data);
    const u32 start = atomic_add(&test->produced, PER_WORKER);
    for (u32 i = start; i < start + PER_WORKER; i += 4) {
        const u32 items[] = {i, i + 1, i + 2, i + 3};
        usize sent = 0;
        while (sent < 4) {
            sent += push_bulk(&test->queue, {items + sent, 4 - sent});
            if (sent < 4) yield_thread();
        }
    }
}

template <usize N>
void consume(void *data) noexcept {
    auto *test = static_cast<Transfer<N> *>(data);
    while (atomic_load(&test->consumed) < TOTAL) {
        if (get_size(test->queue) > (N == 0 ? TOTAL : N)) nostd::abort();
        u32 items[7]      = {};
        const usize count = pop_bulk(&test->queue, items);
        if (!count) {
            yield_thread();
            continue;
        }
        for (usize i = 0; i < count; i += 1) {
            if (items[i] >= TOTAL || atomic_add(&test->seen[items[i]], 1u) != 0) nostd::abort();
        }
        atomic_add(&test->consumed, static_cast<u32>(count));
    }
}

template <usize N>
void check_transfer() {
    Transfer<N> test;
    Thread producers[WORKERS] = {};
    Thread consumers[WORKERS] = {};
    for (usize i = 0; i < WORKERS; i += 1) {
        if (!init(producers + i, produce<N>, &test, false)) nostd::abort();
        if (!init(consumers + i, consume<N>, &test, false)) nostd::abort();
    }
    for (usize i = 0; i < WORKERS; i += 1) {
        join(producers + i);
        join(consumers + i);
    }
    CHECK(test.consumed == TOTAL);
    CHECK(is_empty(test.queue));
    CHECK(!try_pop(&test.queue).popped);
    destroy(&test.queue);
}

} // namespace

void test_mpmc_queue() {
    test::check_queue_storage<MPMC_Queue>();
    check_transfer<0>();
    check_transfer<64>();
}
