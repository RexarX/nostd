#pragma once

#include <nostd/format.hpp>
#include <nostd/mem/aligned_alloc.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/slice.hpp>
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
    CHECK(!is_full(single));
    CHECK(try_push(&single, 42));
    CHECK(is_full(single));
    CHECK(!try_push(&single, 43));
    CHECK(get_size(single) == 1);
    CHECK(!is_empty(single));
    CHECK(pop(&single) == 42);
    CHECK(is_empty(single));
    CHECK(!try_pop(&single).popped);
    destroy(&single);

    Queue_Type<bool, 3> flags;
    constexpr bool bits[] = {false, true};
    CHECK(push(&flags, bits) == 2);
    CHECK(try_push(&flags, bits) == 1);
    CHECK(!pop(&flags) && pop(&flags) && !pop(&flags));
    destroy(&flags);

    Queue_Type<int, 3> fixed;
    CHECK(push(&fixed, Slice<const int>{}) == 0);
    CHECK(pop(&fixed, Slice<int>{}) == 0);
    CHECK(push(&fixed, input) == 3);
    CHECK(!try_push(&fixed, 7));
    CHECK(get_size(fixed) == 3);
    CHECK(pop(&fixed, {output, 2}) == 2);
    CHECK(get_size(fixed) == 1);
    CHECK(!is_full(fixed));
    CHECK(output[0] == 1 && output[1] == 2);
    CHECK(push(&fixed, {input + 3, 3}) == 2);
    CHECK(is_full(fixed));
    CHECK(to_string_view(format<64>("%", fixed)) == "[3, 4, 5]");
    CHECK(pop(&fixed, output) == 3);
    CHECK(output[0] == 3 && output[1] == 4 && output[2] == 5);
    destroy(&fixed);
    CHECK(try_push(&fixed, input) == 3);
    CHECK(try_pop(&fixed, 0) == 0);
    CHECK(pop(&fixed, 2) == 2);
    CHECK(try_push(&fixed, {input + 3, 3}) == 2);
    CHECK(try_pop(&fixed, {output, 2}) == 2);
    CHECK(output[0] == 3 && output[1] == 4);
    CHECK(try_pop(&fixed, USIZE_MAX) == 1);
    CHECK(is_empty(fixed));
    CHECK(push(&fixed, {input, 3}) == 3);
    destroy(&fixed);
    CHECK(is_empty(fixed));
    set_allocator(previous);
    CHECK(counts.allocations == 0);

    Queue_Type<int, 0> queue;
    CHECK(is_empty(queue));
    CHECK(!try_pop(&queue).popped);
    CHECK(to_string_view(format<64>("%", queue)) == "[]");
    CHECK(!try_push(&queue, 1));
    if constexpr (requires { queue.allocator; }) {
        queue.allocator = allocator;
    } else {
        queue._storage.allocator = allocator;
    }
    init(&queue, 2);
    CHECK(counts.allocations > 0);
    CHECK(is_empty(queue));
    const usize reserved = counts.allocations;
    CHECK(try_push(&queue, input) == 2);
    CHECK(try_push(&queue, input) == 0);
    CHECK(try_pop(&queue, output) == 2);
    CHECK(output[0] == 1 && output[1] == 2);
    CHECK(counts.allocations == reserved);
    CHECK(try_push(&queue, 1));
    CHECK(try_push(&queue, 2));
    CHECK(!try_push(&queue, 3));
    CHECK(try_pop(&queue).value == 1);
    CHECK(try_push(&queue, 3));
    CHECK(counts.allocations == reserved);
    CHECK(push(&queue, {input + 3, 3}) == 3);
    CHECK(counts.allocations >= 2);
    CHECK(get_size(queue) == 5);
    CHECK(!is_empty(queue));
    CHECK(to_string_view(format<64>("%", queue)) == "[2, 3, 4, 5, 6]");
    CHECK(try_pop(&queue, output) == 5);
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

    init(&queue, 2, allocator);
    CHECK(push(&queue, {input, 2}) == 2);
    CHECK(push(&queue, {input + 2, 4}) == 4);
    CHECK(pop(&queue, 5) == 5);
    CHECK(pop(&queue) == 6);
    CHECK(try_pop(&queue, 1) == 0);
    destroy(&queue);
    CHECK(counts.frees == counts.allocations);

    struct alignas(64) Item {
        int data[16] = {};
    };
    Queue_Type<Item, 0> aligned;
    Item batch[73] = {};
    for (int i = 0; i < 73; i += 1) {
        batch[i].data[0] = i;
    }
    CHECK(push(&aligned, batch) == 73);
    for (int i = 0; i < 73; i += 1) {
        CHECK(pop(&aligned).data[0] == i);
    }
    destroy(&aligned);
}

} // namespace test
