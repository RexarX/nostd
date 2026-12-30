#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/assert.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/queue.hpp>
#include <nostd/detail/ring.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

// First automatic growth lands here, then capacity doubles.
inline constexpr usize QUEUE_MIN_CAPACITY = 8;

// Oldest element is at `head`. The sequence used by format_one, hash, operator==,
// and operator[] runs from `head` toward newer elements, wrapping at `capacity`.
// to_slice, the slice conversion, and sort rotate that sequence into [0, size).
// The conversion is mutable: a wrapped ring is not one const slice.
// N > 0 stores N elements inline. N == 0 grows through the allocator.
template <Is_Trivial_Value T, usize N = 0>
struct Queue {
    static constexpr usize capacity = N;

    T data[N]  = {};
    usize size = 0;
    usize head = 0;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr operator Slice<T>() noexcept;
};

template <Is_Trivial_Value T>
struct Queue<T, 0> {
    T *data        = nullptr;
    usize size     = 0;
    usize capacity = 0;
    usize head     = 0;
    Allocator allocator;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr operator Slice<T>() noexcept;
};

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T &Queue<T, N>::operator[](usize index) noexcept {
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T &Queue<T>::operator[](usize index) noexcept {
    NOSTD_ASSERT(data != nullptr);
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &Queue<T, N>::operator[](usize index) const noexcept {
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &Queue<T>::operator[](usize index) const noexcept {
    NOSTD_ASSERT(data != nullptr);
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *try_get(Queue<T, N> *queue, usize index) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (index >= queue->size) return nullptr;
    if constexpr (N == 0) {
        NOSTD_ASSERT(queue->data != nullptr);
    }
    return queue->data + detail::get_ring_slot(*queue, index);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *try_get(const Queue<T, N> &queue, usize index) noexcept {
    if (index >= queue.size) return nullptr;
    if constexpr (N == 0) {
        NOSTD_ASSERT(queue.data != nullptr);
    }
    return queue.data + detail::get_ring_slot(queue, index);
}

template <Is_Trivial_Value T>
constexpr void reserve(Queue<T> *queue, usize capacity) noexcept;

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void init(Queue<T> *queue, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(queue->data == nullptr, "Queue is already initialized!");
    if !consteval {
        NOSTD_ASSERT(is_valid(allocator));
    }

    queue->size      = 0;
    queue->capacity  = 0;
    queue->head      = 0;
    queue->allocator = allocator;
    if (capacity > 0) reserve(queue, capacity);
}

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void init_with_allocator(Queue<T> *queue, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(queue->data == nullptr, "Queue is already initialized!");
    if !consteval {
        NOSTD_ASSERT(is_valid(allocator));
    }

    init(queue, 0, allocator);
}

// At compile time the stored allocator is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void destroy(Queue<T> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    detail::destroy_ring(queue);
}

template <Is_Trivial_Value T, usize N>
constexpr void clear(Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    queue->size = 0;
    queue->head = 0;
}

template <Is_Trivial_Value T, usize N>
constexpr void fill(Queue<T, N> *queue, const T &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    for (usize index = 0; index < queue->size; index += 1) {
        (*queue)[index] = value;
    }
}

// At compile time the stored allocator is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Queue<T> *queue, usize capacity) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(queue->size <= queue->capacity);

    if (queue->size == 0) queue->head = 0;
    if (capacity <= queue->capacity) return true;

    detail::remember_ring_allocator(queue);
    const usize old_capacity = queue->capacity;
    T *memory = any_resize_array(queue->allocator, queue->data, old_capacity, capacity);
    if (memory == nullptr) [[unlikely]] {
        return false;
    }

    queue->data     = memory;
    queue->capacity = capacity;
    // The occupied range may wrap. Move the older tail to the end of the new
    // buffer so the free span stays contiguous in front of `head`.
    if (queue->head != 0 && queue->size > old_capacity - queue->head) {
        const usize tail     = old_capacity - queue->head;
        const usize new_head = capacity - tail;
        move(memory + new_head, memory + queue->head, tail);
        queue->head = new_head;
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void reserve(Queue<T> *queue, usize capacity) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (try_reserve(queue, capacity)) [[likely]] {
        return;
    }
    NOSTD_PANIC("Queue allocation failed!");
}

// Drops spare capacity and lays the elements out from index 0.
// Size 0 frees the buffer and keeps the allocator. A failed shrink keeps the
// elements and the capacity. It may still move the sequence to index 0.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Queue<T> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return detail::try_shrink_to_fit_ring(queue);
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Queue<T> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (try_shrink_to_fit(queue)) [[likely]] {
        return;
    }
    NOSTD_PANIC("Queue allocation failed!");
}

template <Is_Trivial_Value T, usize N>
constexpr void push(Queue<T, N> *queue, const T &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    detail::push_ring<false, N>(queue, value, QUEUE_MIN_CAPACITY);
}

template <Is_Trivial_Value T, usize N>
constexpr void push(Queue<T, N> *queue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(values.data != nullptr || values.size == 0);
    detail::push_ring_slice<false, N>(queue, values, QUEUE_MIN_CAPACITY);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push(Queue<T, N> *queue, const T &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return detail::try_push_ring<false>(queue, value);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push(Queue<T, N> *queue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(values.data != nullptr || values.size == 0);
    return detail::try_push_ring_slice<false>(queue, values);
}

template <Is_Trivial_Value T, usize N>
constexpr T pop(Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return detail::pop_ring_first(queue);
}

template <Is_Trivial_Value T, usize N>
constexpr void pop(Queue<T, N> *queue, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (!try_pop(queue, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from queue!", count);
        NOSTD_PANIC("Not enough elements in queue!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void pop(Queue<T, N> *queue, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (!try_pop(queue, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from queue!", output.size);
        NOSTD_PANIC("Not enough elements in queue!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr auto try_pop(Queue<T, N> *queue) noexcept -> Queue_Pop_Result<T> {
    NOSTD_ASSERT(queue != nullptr);
    if (queue->size == 0) return {};
    return {
        .value = pop(queue),
        .popped = true
    };
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop(Queue<T, N> *queue, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return detail::try_pop_ring<true>(queue, count);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop(Queue<T, N> *queue, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > queue->size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop(queue);
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &min(const Queue<T, N> &queue) noexcept {
    static_assert(Is_Less_Comparable<T>, "min() expects the element type to support <!");
    const T *data = queue.data;
    if (data == nullptr || queue.size == 0) [[unlikely]] {
        NOSTD_ASSERT(data != nullptr && queue.size > 0, "min() expects a non-empty range (size: %)!", queue.size);
        NOSTD_PANIC("min() expects a non-empty range!");
    }

    usize best = 0;
    for (usize index = 1; index < queue.size; index += 1) {
        if (detail::ring_at(queue, index) < detail::ring_at(queue, best)) best = index;
    }
    return detail::ring_at(queue, best);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &max(const Queue<T, N> &queue) noexcept {
    static_assert(Is_Less_Comparable<T>, "max() expects the element type to support <!");
    const T *data = queue.data;
    if (data == nullptr || queue.size == 0) [[unlikely]] {
        NOSTD_ASSERT(data != nullptr && queue.size > 0, "max() expects a non-empty range (size: %)!", queue.size);
        NOSTD_PANIC("max() expects a non-empty range!");
    }

    usize best = 0;
    for (usize index = 1; index < queue.size; index += 1) {
        if (detail::ring_at(queue, best) < detail::ring_at(queue, index)) best = index;
    }
    return detail::ring_at(queue, best);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr usize count(const Queue<T, N> &queue, const U &value) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "count() expects the element type to support ==!");
    if constexpr (N == 0) {
        NOSTD_ASSERT(queue.data != nullptr || queue.size == 0);
    }

    usize found = 0;
    for (usize index = 0; index < queue.size; index += 1) {
        if (Default_Equal{}(detail::ring_at(queue, index), value)) found += 1;
    }
    return found;
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator==(const Queue<T, N> &left, const Queue<U, M> &right) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "operator==() expects the element types to support ==!");

    if (left.size != right.size) return false;
    for (usize index = 0; index < left.size; index += 1) {
        if (!Default_Equal{}(detail::ring_at(left, index), detail::ring_at(right, index))) return false;
    }
    return true;
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator!=(const Queue<T, N> &left, const Queue<U, M> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_empty(const Queue<T, N> &queue) noexcept {
    return queue.size == 0;
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] constexpr bool is_full(const Queue<T, N> &queue) noexcept {
    return queue.size >= N;
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Queue<T, N> &queue, const U &needle) noexcept;

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr bool contains(const Queue<T, N> &queue, const U &needle) noexcept {
    return find_index(queue, needle).found;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_first(Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (queue->size == 0) return nullptr;
    return queue->data + queue->head;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_first(const Queue<T, N> &queue) noexcept {
    if (queue.size == 0) return nullptr;
    return queue.data + queue.head;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_last(Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (queue->size == 0) return nullptr;
    return queue->data + detail::get_ring_slot(*queue, queue->size - 1);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_last(const Queue<T, N> &queue) noexcept {
    if (queue.size == 0) return nullptr;
    return &detail::ring_at(queue, queue.size - 1);
}

// Rotates storage so the live range occupies [0, size). Logical order stays the same.
template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(Queue<T, N> *queue) noexcept -> Slice<T> {
    NOSTD_ASSERT(queue != nullptr);
    detail::move_ring_to_front(queue);
    return create_slice(queue->data, queue->size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Queue<T, N>::operator Slice<T>() noexcept {
    return to_slice(this);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr Queue<T>::operator Slice<T>() noexcept {
    return to_slice(this);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Queue<T, N> &queue, const U &needle) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "find_index() expects the element type to support ==!");
    if constexpr (N == 0) {
        NOSTD_ASSERT(queue.data != nullptr || queue.size == 0);
    }

    for (usize index = 0; index < queue.size; index += 1) {
        if (Default_Equal{}(detail::ring_at(queue, index), needle)) {
            return {
                .index = index,
                .found = true
            };
        }
    }
    return {};
}

template <Is_Trivial_Value T, usize N>
constexpr void sort(Queue<T, N> *queue, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    detail::move_ring_to_front(queue);
    sort(queue->data, queue->size, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Queue<T, N> *queue, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    detail::move_ring_to_front(queue);
    sort(queue->data, queue->size, less, allocator);
}

template <Is_Trivial_Value T, usize N>
constexpr void stable_sort(Queue<T, N> *queue, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    detail::move_ring_to_front(queue);
    stable_sort(queue->data, queue->size, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Queue<T, N> *queue, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    detail::move_ring_to_front(queue);
    stable_sort(queue->data, queue->size, less, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(const Queue<T, N> &queue, const Less &less) noexcept {
    if constexpr (N == 0) {
        NOSTD_ASSERT(queue.data != nullptr || queue.size == 0);
    }

    for (usize index = 1; index < queue.size; index += 1) {
        if (less(detail::ring_at(queue, index), detail::ring_at(queue, index - 1))) return false;
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_sorted(const Queue<T, N> &queue) noexcept {
    static_assert(Is_Less_Comparable<T>, "is_sorted() expects the element type to support <!");
    return is_sorted(queue, detail::Sort_Less_Than{});
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Queue<T, N> &value) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    for (usize index = 0; index < value.size; index += 1) {
        if (index > 0) append_ascii(buffer, ", ");
        format_argument(buffer, detail::ring_at(value, index));
    }
    append(buffer, static_cast<Char>(']'));
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr u64 hash(const Queue<T, N> &queue) noexcept {
    return detail::hash_ring(queue);
}

} // namespace nostd
