#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/assert.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/ring.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

// First automatic growth lands here, then capacity doubles.
inline constexpr usize DEQUEUE_MIN_CAPACITY = 8;

// `head` is the front. The sequence used by format_one, hash, operator==, and
// operator[] runs from `head` toward the back, wrapping at `capacity`.
// to_slice, the slice conversion, and sort rotate that sequence into [0, size).
// The conversion is mutable: a wrapped ring is not one const slice.
// N > 0 stores N elements inline. N == 0 grows through the allocator.
template <Is_Trivial_Value T, usize N = 0>
struct Dequeue {
    static constexpr usize capacity = N;

    T data[N]  = {};
    usize size = 0;
    usize head = 0;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr operator Slice<T>() noexcept;
};

template <Is_Trivial_Value T>
struct Dequeue<T, 0> {
    T *data        = nullptr;
    usize size     = 0;
    usize capacity = 0;
    usize head     = 0;
    Allocator allocator;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr operator Slice<T>() noexcept;
};

template <Is_Trivial_Value T>
struct Dequeue_Pop_Result {
    T value     = {};
    bool popped = false;
};

namespace detail {

// `head` is 0 and the elements occupy [0, size) afterwards. A wrapped buffer
// whose pieces both outgrow the new slack is copied in order by the caller.
template <Is_Trivial_Value T>
constexpr void normalize_dequeue(Dequeue<T> *dequeue, T *memory, usize old_capacity) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    NOSTD_ASSERT(memory != nullptr);
    if (dequeue->size == 0 || dequeue->head == 0) {
        dequeue->head = 0;
        return;
    }

    const usize old_head     = dequeue->head;
    const usize size         = dequeue->size;
    const usize new_capacity = dequeue->capacity;
    if (size <= old_capacity - old_head) {
        move(memory, memory + old_head, size);
        dequeue->head = 0;
        return;
    }

    const usize tail   = old_capacity - old_head;
    const usize newest = size - tail;
    const usize slack  = new_capacity - old_capacity;
    NOSTD_ASSERT(tail <= slack || newest <= slack, "Wrapped dequeue growth needs a free copy!");

    // Older elements move to the end of the new buffer. Newer ones stay at index 0.
    const usize new_head = new_capacity - tail;
    move(memory + new_head, memory + old_head, tail);

    if (tail <= slack) {
        // The older run now fits in the gap after the newer run. Rotate that
        // contiguous newer+older sequence into older+newer.
        move(memory + newest, memory + new_head, tail);
        reverse(memory, newest);
        reverse(memory + newest, tail);
        reverse(memory, size);
    } else {
        const usize block = new_head - newest;
        move(memory + block, memory, newest);
        move(memory, memory + block, size);
        reverse(memory, newest);
        reverse(memory + newest, tail);
        reverse(memory, size);
    }
    dequeue->head = 0;
}

} // namespace detail

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T &Dequeue<T, N>::operator[](usize index) noexcept {
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T &Dequeue<T>::operator[](usize index) noexcept {
    NOSTD_ASSERT(data != nullptr);
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &Dequeue<T, N>::operator[](usize index) const noexcept {
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &Dequeue<T>::operator[](usize index) const noexcept {
    NOSTD_ASSERT(data != nullptr);
    return data[detail::get_checked_ring_slot(*this, index)];
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *try_get(Dequeue<T, N> *dequeue, usize index) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (index >= dequeue->size) return nullptr;
    if constexpr (N == 0) {
        NOSTD_ASSERT(dequeue->data != nullptr);
    }

    return dequeue->data + detail::get_ring_slot(*dequeue, index);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *try_get(const Dequeue<T, N> &dequeue, usize index) noexcept {
    if (index >= dequeue.size) return nullptr;
    if constexpr (N == 0) {
        NOSTD_ASSERT(dequeue.data != nullptr);
    }
    return dequeue.data + detail::get_ring_slot(dequeue, index);
}

template <Is_Trivial_Value T>
constexpr void reserve(Dequeue<T> *dequeue, usize capacity) noexcept;

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void init(Dequeue<T> *dequeue, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    NOSTD_ASSERT(dequeue->data == nullptr, "Dequeue is already initialized!");
    if !consteval {
        NOSTD_ASSERT(is_valid(allocator));
    }

    dequeue->size      = 0;
    dequeue->capacity  = 0;
    dequeue->head      = 0;
    dequeue->allocator = allocator;
    if (capacity > 0) reserve(dequeue, capacity);
}

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void init_with_allocator(Dequeue<T> *dequeue, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    NOSTD_ASSERT(dequeue->data == nullptr, "Dequeue is already initialized!");
    if !consteval {
        NOSTD_ASSERT(is_valid(allocator));
    }

    init(dequeue, 0, allocator);
}

// At compile time the stored allocator is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void destroy(Dequeue<T> *dequeue) noexcept {
    detail::destroy_ring(dequeue);
}

template <Is_Trivial_Value T, usize N>
constexpr void clear(Dequeue<T, N> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    dequeue->size = 0;
    dequeue->head = 0;
}

template <Is_Trivial_Value T, usize N>
constexpr void fill(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    for (usize index = 0; index < dequeue->size; index += 1) {
        (*dequeue)[index] = value;
    }
}

// At compile time the stored allocator is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Dequeue<T> *dequeue, usize capacity) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    NOSTD_ASSERT(dequeue->size <= dequeue->capacity);
    if (dequeue->size == 0) dequeue->head = 0;
    if (capacity <= dequeue->capacity) return true;

    detail::remember_ring_allocator(dequeue);
    const usize old_capacity = dequeue->capacity;
    const usize old_head     = dequeue->head;
    const bool wrapped       = old_head != 0 && dequeue->size > old_capacity - old_head;
    if (wrapped) {
        const usize tail   = old_capacity - old_head;
        const usize newest = dequeue->size - tail;
        const usize slack  = capacity - old_capacity;
        // Neither piece fits beside the other in the new slack. Copy the
        // logical order into a fresh buffer instead of rotating in place.
        if (tail > slack && newest > slack) {
            T *fresh = any_allocate_array<T>(dequeue->allocator, capacity);
            if (fresh == nullptr) [[unlikely]] {
                return false;
            }
            for (usize index = 0; index < dequeue->size; index += 1) {
                fresh[index] = detail::ring_at(*dequeue, index);
            }
            any_free_array(dequeue->allocator, dequeue->data);
            dequeue->data     = fresh;
            dequeue->capacity = capacity;
            dequeue->head     = 0;
            return true;
        }
    }

    T *memory = any_resize_array(dequeue->allocator, dequeue->data, old_capacity, capacity);
    if (memory == nullptr) [[unlikely]] {
        return false;
    }

    dequeue->data     = memory;
    dequeue->capacity = capacity;
    detail::normalize_dequeue(dequeue, memory, old_capacity);
    return true;
}

template <Is_Trivial_Value T>
constexpr void reserve(Dequeue<T> *dequeue, usize capacity) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (try_reserve(dequeue, capacity)) [[likely]] {
        return;
    }
    NOSTD_PANIC("Dequeue allocation failed!");
}

// Drops spare capacity and lays the elements out from index 0.
// Size 0 frees the buffer and keeps the allocator. A failed shrink keeps the
// elements and the capacity. It may still move the sequence to index 0.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Dequeue<T> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_shrink_to_fit_ring(dequeue);
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Dequeue<T> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (try_shrink_to_fit(dequeue)) [[likely]] {
        return;
    }
    NOSTD_PANIC("Dequeue allocation failed!");
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push_last(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_push_ring<false>(dequeue, value);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push_last(Dequeue<T, N> *dequeue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_push_ring_slice<false>(dequeue, values);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push_first(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_push_ring<true>(dequeue, value);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push_first(Dequeue<T, N> *dequeue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_push_ring_slice<true>(dequeue, values);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return try_push_last(dequeue, value);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push(Dequeue<T, N> *dequeue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return try_push_last(dequeue, values);
}

template <Is_Trivial_Value T, usize N>
constexpr void push_last(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::push_ring<false, N>(dequeue, value, DEQUEUE_MIN_CAPACITY);
}

template <Is_Trivial_Value T, usize N>
constexpr void push_last(Dequeue<T, N> *dequeue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::push_ring_slice<false, N>(dequeue, values, DEQUEUE_MIN_CAPACITY);
}

template <Is_Trivial_Value T, usize N>
constexpr void push_first(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::push_ring<true, N>(dequeue, value, DEQUEUE_MIN_CAPACITY);
}

template <Is_Trivial_Value T, usize N>
constexpr void push_first(Dequeue<T, N> *dequeue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::push_ring_slice<true, N>(dequeue, values, DEQUEUE_MIN_CAPACITY);
}

template <Is_Trivial_Value T, usize N>
constexpr void push(Dequeue<T, N> *dequeue, const T &value) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    push_last(dequeue, value);
}

template <Is_Trivial_Value T, usize N>
constexpr void push(Dequeue<T, N> *dequeue, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    push_last(dequeue, values);
}

template <Is_Trivial_Value T, usize N>
constexpr T pop_first(Dequeue<T, N> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::pop_ring_first(dequeue);
}

template <Is_Trivial_Value T, usize N>
constexpr T pop_last(Dequeue<T, N> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (dequeue->size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Dequeue is empty!");
        NOSTD_PANIC("Dequeue is empty!");
    }

    const usize slot = detail::get_ring_slot(*dequeue, dequeue->size - 1);
    const T value    = dequeue->data[slot];
    dequeue->size -= 1;
    if (dequeue->size == 0) dequeue->head = 0;
    return value;
}

template <Is_Trivial_Value T, usize N>
constexpr auto try_pop_last(Dequeue<T, N> *dequeue) noexcept -> Dequeue_Pop_Result<T> {
    NOSTD_ASSERT(dequeue != nullptr);
    if (dequeue->size == 0) return {};
    return {
        .value = pop_last(dequeue),
        .popped = true
    };
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop_last(Dequeue<T, N> *dequeue, usize count) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_pop_ring<false>(dequeue, count);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop_last(Dequeue<T, N> *dequeue, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > dequeue->size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop_last(dequeue);
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr auto try_pop_first(Dequeue<T, N> *dequeue) noexcept -> Dequeue_Pop_Result<T> {
    NOSTD_ASSERT(dequeue != nullptr);
    if (dequeue->size == 0) return {};
    return {
        .value = pop_first(dequeue),
        .popped = true
    };
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop_first(Dequeue<T, N> *dequeue, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > dequeue->size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop_first(dequeue);
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop_first(Dequeue<T, N> *dequeue, usize count) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    return detail::try_pop_ring<true>(dequeue, count);
}

template <Is_Trivial_Value T, usize N>
constexpr void pop_first(Dequeue<T, N> *dequeue, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (!try_pop_first(dequeue, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from dequeue!", output.size);
        NOSTD_PANIC("Not enough elements in dequeue!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void pop_first(Dequeue<T, N> *dequeue, usize count) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (!try_pop_first(dequeue, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from dequeue!", count);
        NOSTD_PANIC("Not enough elements in dequeue!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void pop_last(Dequeue<T, N> *dequeue, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (!try_pop_last(dequeue, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from dequeue!", output.size);
        NOSTD_PANIC("Not enough elements in dequeue!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void pop_last(Dequeue<T, N> *dequeue, usize count) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (!try_pop_last(dequeue, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from dequeue!", count);
        NOSTD_PANIC("Not enough elements in dequeue!");
    }
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &min(const Dequeue<T, N> &dequeue) noexcept {
    static_assert(Is_Less_Comparable<T>, "min() expects the element type to support <!");
    const T *data = dequeue.data;
    if (data == nullptr || dequeue.size == 0) [[unlikely]] {
        NOSTD_ASSERT(data != nullptr && dequeue.size > 0, "min() expects a non-empty range (size: %)!", dequeue.size);
        NOSTD_PANIC("min() expects a non-empty range!");
    }

    usize best = 0;
    for (usize index = 1; index < dequeue.size; index += 1) {
        if (detail::ring_at(dequeue, index) < detail::ring_at(dequeue, best)) best = index;
    }
    return detail::ring_at(dequeue, best);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &max(const Dequeue<T, N> &dequeue) noexcept {
    static_assert(Is_Less_Comparable<T>, "max() expects the element type to support <!");
    const T *data = dequeue.data;
    if (data == nullptr || dequeue.size == 0) [[unlikely]] {
        NOSTD_ASSERT(data != nullptr && dequeue.size > 0, "max() expects a non-empty range (size: %)!", dequeue.size);
        NOSTD_PANIC("max() expects a non-empty range!");
    }

    usize best = 0;
    for (usize index = 1; index < dequeue.size; index += 1) {
        if (detail::ring_at(dequeue, best) < detail::ring_at(dequeue, index)) best = index;
    }
    return detail::ring_at(dequeue, best);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr usize count(const Dequeue<T, N> &dequeue, const U &value) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "count() expects the element type to support ==!");
    if constexpr (N == 0) {
        NOSTD_ASSERT(dequeue.data != nullptr || dequeue.size == 0);
    }

    usize found = 0;
    for (usize index = 0; index < dequeue.size; index += 1) {
        if (Default_Equal{}(detail::ring_at(dequeue, index), value)) found += 1;
    }
    return found;
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator==(const Dequeue<T, N> &left, const Dequeue<U, M> &right) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "operator==() expects the element types to support ==!");

    if (left.size != right.size) return false;
    for (usize index = 0; index < left.size; index += 1) {
        if (!Default_Equal{}(detail::ring_at(left, index), detail::ring_at(right, index))) return false;
    }
    return true;
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator!=(const Dequeue<T, N> &left, const Dequeue<U, M> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_empty(const Dequeue<T, N> &dequeue) noexcept {
    return dequeue.size == 0;
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] constexpr bool is_full(const Dequeue<T, N> &dequeue) noexcept {
    return dequeue.size >= N;
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Dequeue<T, N> &dequeue, const U &needle) noexcept;

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr bool contains(const Dequeue<T, N> &dequeue, const U &needle) noexcept {
    return find_index(dequeue, needle).found;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_first(Dequeue<T, N> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (dequeue->size == 0) return nullptr;
    return dequeue->data + dequeue->head;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_first(const Dequeue<T, N> &dequeue) noexcept {
    if (dequeue.size == 0) return nullptr;
    return dequeue.data + dequeue.head;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_last(Dequeue<T, N> *dequeue) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    if (dequeue->size == 0) return nullptr;
    return dequeue->data + detail::get_ring_slot(*dequeue, dequeue->size - 1);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_last(const Dequeue<T, N> &dequeue) noexcept {
    if (dequeue.size == 0) return nullptr;
    return &detail::ring_at(dequeue, dequeue.size - 1);
}

// Rotates storage so the live range occupies [0, size). Logical order stays the same.
template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(Dequeue<T, N> *dequeue) noexcept -> Slice<T> {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::move_ring_to_front(dequeue);
    return create_slice(dequeue->data, dequeue->size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Dequeue<T, N>::operator Slice<T>() noexcept {
    return to_slice(this);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr Dequeue<T>::operator Slice<T>() noexcept {
    return to_slice(this);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Dequeue<T, N> &dequeue, const U &needle) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "find_index() expects the element type to support ==!");
    if constexpr (N == 0) {
        NOSTD_ASSERT(dequeue.data != nullptr || dequeue.size == 0);
    }

    for (usize index = 0; index < dequeue.size; index += 1) {
        if (Default_Equal{}(detail::ring_at(dequeue, index), needle)) {
            return {
                .index = index,
                .found = true
            };
        }
    }
    return {};
}

template <Is_Trivial_Value T, usize N>
constexpr void sort(Dequeue<T, N> *dequeue, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::move_ring_to_front(dequeue);
    sort(dequeue->data, dequeue->size, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Dequeue<T, N> *dequeue, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::move_ring_to_front(dequeue);
    sort(dequeue->data, dequeue->size, less, allocator);
}

template <Is_Trivial_Value T, usize N>
constexpr void stable_sort(Dequeue<T, N> *dequeue, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::move_ring_to_front(dequeue);
    stable_sort(dequeue->data, dequeue->size, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Dequeue<T, N> *dequeue, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(dequeue != nullptr);
    detail::move_ring_to_front(dequeue);
    stable_sort(dequeue->data, dequeue->size, less, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(const Dequeue<T, N> &dequeue, const Less &less) noexcept {
    if constexpr (N == 0) {
        NOSTD_ASSERT(dequeue.data != nullptr || dequeue.size == 0);
    }

    for (usize index = 1; index < dequeue.size; index += 1) {
        if (less(detail::ring_at(dequeue, index), detail::ring_at(dequeue, index - 1))) return false;
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_sorted(const Dequeue<T, N> &dequeue) noexcept {
    static_assert(Is_Less_Comparable<T>, "is_sorted() expects the element type to support <!");
    return is_sorted(dequeue, detail::Sort_Less_Than{});
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Dequeue<T, N> &value) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    for (usize index = 0; index < value.size; index += 1) {
        if (index > 0) append_ascii(buffer, ", ");
        format_argument(buffer, detail::ring_at(value, index));
    }
    append(buffer, static_cast<Char>(']'));
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr u64 hash(const Dequeue<T, N> &dequeue) noexcept {
    return detail::hash_ring(dequeue);
}

} // namespace nostd
