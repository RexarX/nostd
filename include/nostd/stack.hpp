#pragma once

#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

// Bottom is index 0. get_top is the last element. format_one, hash, operator==,
// to_slice, and the slice conversion use that bottom-to-top sequence. sort
// reorders it, so the new last element becomes the top.
template <Is_Trivial_Value T, usize N = 0>
struct Stack {
    Array<T, N> items;

    [[nodiscard]] constexpr operator Slice<T>() noexcept;
    [[nodiscard]] constexpr operator Slice<const T>() const noexcept;
};

template <Is_Trivial_Value T>
struct Stack_Pop_Result {
    T value     = {};
    bool popped = false;
};

template <Is_Trivial_Value T>
constexpr void init(Stack<T> *stack, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    init(&stack->items, capacity, allocator);
}

template <Is_Trivial_Value T>
constexpr void init_with_allocator(Stack<T> *stack, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    init(stack, 0, allocator);
}

template <Is_Trivial_Value T>
constexpr void destroy(Stack<T> *stack) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    destroy(&stack->items);
}

template <Is_Trivial_Value T, usize N>
constexpr void clear(Stack<T, N> *stack) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    clear(&stack->items);
}

template <Is_Trivial_Value T, usize N>
constexpr void fill(Stack<T, N> *stack, const T &value) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    fill(&stack->items, value);
}

template <Is_Trivial_Value T>
constexpr void reserve(Stack<T> *stack, usize capacity) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    reserve(&stack->items, capacity);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Stack<T> *stack, usize capacity) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return try_reserve(&stack->items, capacity);
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Stack<T> *stack) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    shrink_to_fit(&stack->items);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Stack<T> *stack) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return try_shrink_to_fit(&stack->items);
}

template <Is_Trivial_Value T, usize N>
constexpr void push(Stack<T, N> *stack, const T &value) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    append(&stack->items, value);
}

template <Is_Trivial_Value T, usize N>
constexpr void push(Stack<T, N> *stack, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    append(&stack->items, values);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push(Stack<T, N> *stack, const T &value) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return try_append(&stack->items, value);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_push(Stack<T, N> *stack, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return try_append(&stack->items, values);
}

template <Is_Trivial_Value T, usize N>
constexpr T pop(Stack<T, N> *stack) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return pop(&stack->items);
}

template <Is_Trivial_Value T, usize N>
constexpr void pop(Stack<T, N> *stack, usize count) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    pop(&stack->items, count);
}

template <Is_Trivial_Value T, usize N>
constexpr void pop(Stack<T, N> *stack, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    pop(&stack->items, output);
}

template <Is_Trivial_Value T, usize N>
constexpr auto try_pop(Stack<T, N> *stack) noexcept -> Stack_Pop_Result<T> {
    NOSTD_ASSERT(stack != nullptr);
    if (stack->items.size == 0) return {};
    return {
        .value = pop(stack),
        .popped = true
    };
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop(Stack<T, N> *stack, usize count) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return try_pop(&stack->items, count);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop(Stack<T, N> *stack, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return try_pop(&stack->items, output);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &min(const Stack<T, N> &stack) noexcept {
    return min(stack.items);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &max(const Stack<T, N> &stack) noexcept {
    return max(stack.items);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr usize count(const Stack<T, N> &stack, const U &value) noexcept {
    return count(stack.items, value);
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator==(const Stack<T, N> &left, const Stack<U, M> &right) noexcept {
    return left.items == right.items;
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator!=(const Stack<T, N> &left, const Stack<U, M> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_empty(const Stack<T, N> &stack) noexcept {
    return is_empty(stack.items);
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] constexpr bool is_full(const Stack<T, N> &stack) noexcept {
    return is_full(stack.items);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr bool contains(const Stack<T, N> &stack, const U &needle) noexcept {
    return contains(stack.items, needle);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_top(Stack<T, N> *stack) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    return get_last(&stack->items);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_top(const Stack<T, N> &stack) noexcept {
    return get_last(stack.items);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(Stack<T, N> *stack) noexcept -> Slice<T> {
    NOSTD_ASSERT(stack != nullptr);
    return stack->items;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(const Stack<T, N> &stack) noexcept -> Slice<const T> {
    return stack.items;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Stack<T, N>::operator Slice<T>() noexcept {
    return to_slice(this);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Stack<T, N>::operator Slice<const T>() const noexcept {
    return to_slice(*this);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Stack<T, N> &stack, const U &needle) noexcept {
    return find_index(stack.items, needle);
}

template <Is_Trivial_Value T, usize N>
constexpr void sort(Stack<T, N> *stack, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    sort(&stack->items, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Stack<T, N> *stack, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    sort(&stack->items, less, allocator);
}

template <Is_Trivial_Value T, usize N>
constexpr void stable_sort(Stack<T, N> *stack, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    stable_sort(&stack->items, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Stack<T, N> *stack, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(stack != nullptr);
    stable_sort(&stack->items, less, allocator);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_sorted(const Stack<T, N> &stack) noexcept {
    return is_sorted(stack.items);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(const Stack<T, N> &stack, const Less &less) noexcept {
    return is_sorted(stack.items, less);
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Stack<T, N> &value) noexcept {
    format_array(buffer, value.items.data, value.items.size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr u64 hash(const Stack<T, N> &stack) noexcept {
    return hash_range<const T>(stack.items);
}

} // namespace nostd
