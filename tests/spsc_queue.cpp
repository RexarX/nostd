#include <nostd/spsc_queue.hpp>

#include <nostd/process.hpp>
#include <nostd/thread.hpp>
#include <nostd/types.hpp>

#include "check.hpp"
#include "concurrent_queue.hpp"

using namespace nostd;

namespace {

constexpr int ITEM_COUNT = 50000;

template <usize N>
void produce(void *data) noexcept {
    auto *queue = static_cast<SPSC_Queue<int, N> *>(data);
    for (int i = 0; i < ITEM_COUNT;) {
        const int values[] = {i, i + 1, i + 2, i + 3, i + 4};
        const usize count  = ITEM_COUNT - i < 5 ? static_cast<usize>(ITEM_COUNT - i) : 5;
        const usize sent   = push_bulk(queue, {values, count});
        if (!sent) yield_thread();
        i += static_cast<int>(sent);
    }
}

template <usize N>
void check_transfer() {
    SPSC_Queue<int, N> queue;
    Thread producer;
    if (!init(&producer, produce<N>, &queue, false)) nostd::abort();
    int expected = 0;
    while (expected != ITEM_COUNT) {
        CHECK(get_size(queue) <= (N == 0 ? static_cast<usize>(ITEM_COUNT) : N));
        int values[13]       = {};
        const usize received = pop_bulk(&queue, values);
        if (!received) yield_thread();
        for (usize i = 0; i < received; i += 1) {
            CHECK(values[i] == expected);
            expected += 1;
        }
    }
    join(&producer);
    CHECK(is_empty(queue));
    CHECK(!try_pop(&queue).popped);
    destroy(&queue);
}

} // namespace

void test_spsc_queue() {
    test::check_queue_storage<SPSC_Queue>();
    check_transfer<0>();
    check_transfer<31>();
}
