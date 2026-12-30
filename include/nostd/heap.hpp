#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

// Binary heap over `items`. Index 0 is the first element in `less` order.
// format_one, hash, operator==, to_slice, and the slice conversion follow that
// array, not sorted order, so two heaps with the same values in a different
// layout do not compare equal. min and max scan values with operator<, which
// can differ from the heap order.
template <Is_Trivial_Value T, usize N = 0>
struct Heap {
    Array<T, N> items;

    [[nodiscard]] constexpr operator Slice<T>() noexcept;
    [[nodiscard]] constexpr operator Slice<const T>() const noexcept;
};

template <Is_Trivial_Value T>
struct Heap_Pop_Result {
    T value     = {};
    bool popped = false;
};

namespace detail {

struct Heap_Less_Than {
    template <typename T>
    [[nodiscard]] constexpr bool operator()(const T &left, const T &right) const noexcept {
        return left < right;
    }
};

template <typename T, typename Less>
constexpr void sift_up(T *data, usize index, const Less &less) noexcept {
    while (index > 0) {
        const usize parent = (index - 1) / 2;
        if (!less(data[index], data[parent])) break;
        swap(data + index, data + parent);
        index = parent;
    }
}

template <typename T, typename Less>
constexpr void sift_down(T *data, usize size, usize index, const Less &less) noexcept {
    while (true) {
        if (index > (USIZE_MAX - 1) / 2) break;
        const usize left = index * 2 + 1;
        if (left >= size) break;
        const usize right = left + 1;
        usize best        = left;
        if (right < size && less(data[right], data[left])) best = right;
        if (!less(data[best], data[index])) break;
        swap(data + index, data + best);
        index = best;
    }
}

template <Is_Trivial_Value T, usize N, typename Less>
constexpr void restore_heap(Heap<T, N> *heap, usize added, const Less &less) noexcept {
    NOSTD_ASSERT(heap != nullptr);

    const usize size = heap->items.size;
    if (added < size / 2) {
        for (usize index = size - added; index < size; index += 1) {
            sift_up(heap->items.data, index, less);
        }
    } else {
        for (usize index = size / 2; index > 0; index -= 1) {
            sift_down(heap->items.data, size, index - 1, less);
        }
    }
}

} // namespace detail

template <Is_Trivial_Value T>
constexpr void init(Heap<T> *heap, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    init(&heap->items, capacity, allocator);
}

template <Is_Trivial_Value T>
constexpr void init_with_allocator(Heap<T> *heap, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    init(heap, 0, allocator);
}

template <Is_Trivial_Value T>
constexpr void destroy(Heap<T> *heap) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    destroy(&heap->items);
}

template <Is_Trivial_Value T, usize N>
constexpr void clear(Heap<T, N> *heap) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    clear(&heap->items);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Heap<T> *heap, usize capacity) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    return try_reserve(&heap->items, capacity);
}

template <Is_Trivial_Value T>
constexpr void reserve(Heap<T> *heap, usize capacity) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    reserve(&heap->items, capacity);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Heap<T> *heap) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    return try_shrink_to_fit(&heap->items);
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Heap<T> *heap) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    shrink_to_fit(&heap->items);
}

template <Is_Trivial_Value T, usize N>
constexpr void fill(Heap<T, N> *heap, const T &value) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    fill(&heap->items, value);
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void push(Heap<T, N> *heap, const T &value, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    append(&heap->items, value);
    detail::sift_up(heap->items.data, heap->items.size - 1, less);
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void push(Heap<T, N> *heap, Slice<const Identity<T>> values, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    append(&heap->items, values);
    detail::restore_heap(heap, values.size, less);
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_push(Heap<T, N> *heap, const T &value, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);

    if (!try_append(&heap->items, value)) return false;
    detail::sift_up(heap->items.data, heap->items.size - 1, less);
    return true;
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_push(Heap<T, N> *heap, Slice<const Identity<T>> values, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);

    if (!try_append(&heap->items, values)) return false;
    detail::restore_heap(heap, values.size, less);
    return true;
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr T pop(Heap<T, N> *heap, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (heap->items.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Heap is empty!");
        NOSTD_PANIC("Heap is empty!");
    }

    T result = heap->items.data[0];
    heap->items.size -= 1;
    if (heap->items.size > 0) {
        heap->items.data[0] = heap->items.data[heap->items.size];
        detail::sift_down(heap->items.data, heap->items.size, 0, less);
    }
    return result;
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void pop(Heap<T, N> *heap, usize count, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (!try_pop(heap, count, less)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from heap!", count);
        NOSTD_PANIC("Not enough elements in heap!");
    }
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void pop(Heap<T, N> *heap, Slice<Identity<T>> output, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (!try_pop(heap, output, less)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from heap!", output.size);
        NOSTD_PANIC("Not enough elements in heap!");
    }
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr auto try_pop(Heap<T, N> *heap, const Less &less = {}) noexcept -> Heap_Pop_Result<T> {
    NOSTD_ASSERT(heap != nullptr);
    if (heap->items.size == 0) return {};
    return {
        .value = pop(heap, less),
        .popped = true
    };
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_pop(Heap<T, N> *heap, usize count, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (count > heap->items.size) return false;
    if (count == heap->items.size) {
        clear(heap);
        return true;
    }
    for (usize index = 0; index < count; index += 1) {
        remove(heap, 0, less);
    }
    return true;
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_pop(Heap<T, N> *heap, Slice<Identity<T>> output, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > heap->items.size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop(heap, less);
    }
    return true;
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void remove(Heap<T, N> *heap, usize index, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (index >= heap->items.size) [[unlikely]] {
        NOSTD_ASSERT(false, "Heap index (%) is out of bounds (size: %)!", index, heap->items.size);
        NOSTD_PANIC("Heap index is out of bounds!");
    }

    heap->items.size -= 1;
    if (index == heap->items.size) return;

    heap->items.data[index] = heap->items.data[heap->items.size];
    if (index > 0) {
        const usize parent = (index - 1) / 2;
        if (less(heap->items.data[index], heap->items.data[parent])) {
            detail::sift_up(heap->items.data, index, less);
            return;
        }
    }
    detail::sift_down(heap->items.data, heap->items.size, index, less);
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void remove(Heap<T, N> *heap, usize index, usize count, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (!try_remove(heap, index, count, less)) [[unlikely]] {
        NOSTD_ASSERT(false, "Heap range (index: %, count: %) is out of bounds!", index, count);
        NOSTD_PANIC("Heap range is out of bounds!");
    }
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_remove(Heap<T, N> *heap, usize index, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);

    if (index >= heap->items.size) return false;
    remove(heap, index, less);
    return true;
}

// Indices refer to the layout before removal. Restore the heap only once.
template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_remove(Heap<T, N> *heap, usize index, usize count, const Less &less = {}) noexcept {
    NOSTD_ASSERT(heap != nullptr);

    if (count == 1) return try_remove(heap, index, less);
    if (!try_remove(&heap->items, index, count)) return false;
    if (count != 0) detail::restore_heap(heap, heap->items.size, less);
    return true;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &min(const Heap<T, N> &heap) noexcept {
    return min(heap.items);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &max(const Heap<T, N> &heap) noexcept {
    return max(heap.items);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr usize count(const Heap<T, N> &heap, const U &value) noexcept {
    return count(heap.items, value);
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator==(const Heap<T, N> &left, const Heap<U, M> &right) noexcept {
    return ranges_equal(left.items.data, left.items.size, right.items.data, right.items.size);
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator!=(const Heap<T, N> &left, const Heap<U, M> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_empty(const Heap<T, N> &heap) noexcept {
    return is_empty(heap.items);
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] constexpr bool is_full(const Heap<T, N> &heap) noexcept {
    return is_full(heap.items);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool contains(const Heap<T, N> &heap, const T &value) noexcept {
    return contains(heap.items.data, heap.items.size, value);
}

template <Is_Trivial_Value T, usize N, typename Less = detail::Heap_Less_Than>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_valid(const Heap<T, N> &heap, const Less &less = {}) noexcept {
    for (usize index = 1; index < heap.items.size; index += 1) {
        const usize parent = (index - 1) / 2;
        if (less(heap.items.data[index], heap.items.data[parent])) return false;
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_top(Heap<T, N> *heap) noexcept {
    NOSTD_ASSERT(heap != nullptr);
    if (heap->items.size == 0) return nullptr;
    return heap->items.data;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_top(const Heap<T, N> &heap) noexcept {
    if (heap.items.size == 0) return nullptr;
    return heap.items.data;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(Heap<T, N> *heap) noexcept -> Slice<T> {
    NOSTD_ASSERT(heap != nullptr);
    return heap->items;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(const Heap<T, N> &heap) noexcept -> Slice<const T> {
    return heap.items;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Heap<T, N>::operator Slice<T>() noexcept {
    return to_slice(this);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Heap<T, N>::operator Slice<const T>() const noexcept {
    return to_slice(*this);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Heap<T, N> &heap, const U &needle) noexcept {
    return find_index(heap.items, needle);
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Heap<T, N> &value) noexcept {
    format_array(buffer, value.items.data, value.items.size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr u64 hash(const Heap<T, N> &heap) noexcept {
    return hash_range<const T>(heap.items);
}

} // namespace nostd
