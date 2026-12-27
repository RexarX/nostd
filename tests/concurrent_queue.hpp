#pragma once

#include <nostd/format.hpp>
#include <nostd/mem/aligned_alloc.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>

#include "check.hpp"

namespace test {

struct Queue_Allocations {
    nostd::usize allocations = 0;
    nostd::usize frees       = 0;
};

inline void *count_queue_allocations(
        nostd::Allocator_Mode mode,
        nostd::usize size,
        nostd::usize old_size,
        nostd::usize alignment,
        void *memory,
        void *data) noexcept {
    auto *counts = static_cast<Queue_Allocations *>(data);
    if (mode == nostd::Allocator_Mode::ALLOCATE) counts->allocations += 1;
    if (mode == nostd::Allocator_Mode::FREE)     counts->frees += 1;
    return nostd::HEAP_ALLOCATOR.proc(mode, size, old_size, alignment, memory, nullptr);
}

template <template <typename, nostd::usize> typename Queue_Type>
void check_queue_storage() {
    using namespace nostd;
    Queue_Allocations counts;
    const Allocator allocator = {
        .proc = count_queue_allocations,
        .data = &counts
    };
    const Allocator previous  = set_allocator(allocator);
    const int input[]         = {1, 2, 3, 4, 5, 6};
    int output[8]             = {};

    Queue_Type<int, 1> single;
    CHECK(is_empty(single));
    CHECK(try_push(&single, 42));
    CHECK(!try_push(&single, 43));
    CHECK(get_size(single) == 1);
    CHECK(!is_empty(single));
    CHECK(pop(&single) == 42);
    CHECK(is_empty(single));
    CHECK(!try_pop(&single).popped);
    destroy(&single);

    Queue_Type<int, 3> fixed;
    CHECK(push_bulk(&fixed, nullptr, 0) == 0);
    CHECK(pop_bulk(&fixed, nullptr, 0) == 0);
    CHECK(push_bulk(&fixed, input, 6) == 3);
    CHECK(!try_push(&fixed, 7));
    CHECK(get_size(fixed) == 3);
    CHECK(pop_bulk(&fixed, output, 2) == 2);
    CHECK(get_size(fixed) == 1);
    CHECK(output[0] == 1 && output[1] == 2);
    CHECK(push_bulk(&fixed, input + 3, 3) == 2);
    CHECK(to_string_view(format<64>("%", fixed)) == "[3, 4, 5]");
    CHECK(pop_bulk(&fixed, output, 8) == 3);
    CHECK(output[0] == 3 && output[1] == 4 && output[2] == 5);
    destroy(&fixed);
    CHECK(push_bulk(&fixed, input, 3) == 3);
    destroy(&fixed);
    CHECK(is_empty(fixed));
    set_allocator(previous);
    CHECK(counts.allocations == 0);

    Queue_Type<int, 0> queue;
    CHECK(is_empty(queue));
    CHECK(!try_pop(&queue).popped);
    CHECK(to_string_view(format<64>("%", queue)) == "[]");
    init(&queue, 2, allocator);
    CHECK(is_empty(queue));
    CHECK(push_bulk(&queue, input, 2) == 2);
    CHECK(try_pop(&queue).value == 1);
    push(&queue, 3);
    CHECK(push_bulk(&queue, input + 3, 3) == 3);
    CHECK(counts.allocations >= 2);
    CHECK(get_size(queue) == 5);
    CHECK(!is_empty(queue));
    CHECK(to_string_view(format<64>("%", queue)) == "[2, 3, 4, 5, 6]");
    CHECK(pop_bulk(&queue, output, 8) == 5);
    CHECK(is_empty(queue));
    for (int i = 0; i < 5; i += 1) {
        CHECK(output[i] == i + 2);
    }
    const usize grown = counts.allocations;
    for (int i = 0; i < 128; i += 1) {
        push(&queue, i);
        CHECK(try_pop(&queue).value == i);
    }
    CHECK(counts.allocations == grown);
    push(&queue, 42);
    destroy(&queue);
    CHECK(is_empty(queue));
    CHECK(counts.frees == counts.allocations);
    CHECK(!try_pop(&queue).popped);

    struct alignas(64) Item {
        int data[16] = {};
    };
    Queue_Type<Item, 0> aligned;
    Item batch[73] = {};
    for (int i = 0; i < 73; i += 1) {
        batch[i].data[0] = i;
    }
    CHECK(push_bulk(&aligned, batch, 73) == 73);
    for (int i = 0; i < 73; i += 1) {
        CHECK(pop(&aligned).data[0] == i);
    }
    destroy(&aligned);
}

} // namespace test
