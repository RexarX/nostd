#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/assert.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/slice.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/detail/format_string.hpp>

namespace nostd {

// First automatic growth lands here, then capacity doubles.
inline constexpr usize ARRAY_MIN_CAPACITY = 8;

// N > 0 stores N elements inline. Array<T> grows through its allocator.
template <Is_Trivial_Value T, usize N = 0>
struct Array {
    T data[N]  = {};
    usize size = 0;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr operator Slice<T>() noexcept;
    [[nodiscard]] constexpr operator Slice<const T>() const noexcept;
};

template <Is_Trivial_Value T>
struct Array<T, 0> {
    T *data             = nullptr;
    usize size          = 0;
    usize capacity      = 0;
    // Empty until init() or the first growing call, which stores get_allocator().
    Allocator allocator;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr operator Slice<T>() noexcept;
    [[nodiscard]] constexpr operator Slice<const T>() const noexcept;
};

template <Is_Trivial_Value T>
struct Array_Pop_Result {
    T value     = {};
    bool popped = false;
};

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T &Array<T>::operator[](usize index) noexcept {
    NOSTD_ASSERT(data != nullptr);
    if (index >= size) [[unlikely]] {
        NOSTD_ASSERT(false, "Array index (%) is out of bounds (size: %)!", index, size);
        NOSTD_PANIC("Array index is out of bounds!");
    }
    return data[index];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &Array<T>::operator[](usize index) const noexcept {
    NOSTD_ASSERT(data != nullptr);
    if (index >= size) [[unlikely]] {
        NOSTD_ASSERT(false, "Array index (%) is out of bounds (size: %)!", index, size);
        NOSTD_PANIC("Array index is out of bounds!");
    }
    return data[index];
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T &Array<T, N>::operator[](usize index) noexcept {
    if (index >= size) [[unlikely]] {
        NOSTD_ASSERT(false, "Array index (%) is out of bounds (size: %)!", index, size);
        NOSTD_PANIC("Array index is out of bounds!");
    }
    return data[index];
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &Array<T, N>::operator[](usize index) const noexcept {
    if (index >= size) [[unlikely]] {
        NOSTD_ASSERT(false, "Array index (%) is out of bounds (size: %)!", index, size);
        NOSTD_PANIC("Array index is out of bounds!");
    }
    return data[index];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr Array<T>::operator Slice<T>() noexcept {
    return create_slice(data, size);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr Array<T>::operator Slice<const T>() const noexcept {
    return create_slice(static_cast<const T *>(data), size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Array<T, N>::operator Slice<T>() noexcept {
    return create_slice(data, size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr Array<T, N>::operator Slice<const T>() const noexcept {
    return create_slice(static_cast<const T *>(data), size);
}

namespace detail {

// At compile time the allocator is left empty. any_* ignores it and uses new/delete.
template <Is_Trivial_Value T>
constexpr void remember_allocator(::nostd::Array<T> *array) noexcept {
    if (is_valid(array->allocator)) [[likely]] {
        return;
    }
    if consteval {
        return;
    }

    array->allocator = get_allocator();
    NOSTD_ASSERT(is_valid(array->allocator));
}

} // namespace detail

template <Is_Trivial_Value T>
constexpr void reserve(Array<T> *array, usize capacity) noexcept;

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr usize get_capacity(const Array<T, N> &array) noexcept;

template <Is_Trivial_Value T, usize N>
constexpr void append(Array<T, N> *array, Slice<const Identity<T>> values) noexcept;

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void init(Array<T> *array, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(array->data == nullptr, "Array is already initialized!");
    if !consteval {
        NOSTD_ASSERT(is_valid(allocator));
    }

    array->size      = 0;
    array->capacity  = 0;
    array->allocator = allocator;
    if (capacity > 0) reserve(array, capacity);
}

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void init_with_allocator(Array<T> *array, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(array->data == nullptr, "Array is already initialized!");
    if !consteval {
        NOSTD_ASSERT(is_valid(allocator));
    }

    init(array, 0, allocator);
}

// At compile time `allocator` is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto create_array(
        Slice<const T> values,
        Allocator allocator = get_allocator()) noexcept -> Array<T> {
    Array<T> array;
    init(&array, values.size, allocator);
    append(&array, values);
    return array;
}

// At compile time the stored allocator is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
constexpr void destroy(Array<T> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (array->data != nullptr) {
        if !consteval {
            NOSTD_ASSERT(is_valid(array->allocator));
        }
        any_free_array(array->allocator, array->data);
    }
    array->data      = nullptr;
    array->size      = 0;
    array->capacity  = 0;
    array->allocator = {};
}

template <Is_Trivial_Value T, usize N>
constexpr void clear(Array<T, N> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);
    array->size = 0;
}

template <Is_Trivial_Value T, usize N>
constexpr void fill(Array<T, N> *array, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    fill(array->data, value, array->size);
}

// At compile time the stored allocator is ignored and storage comes from new/delete.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Array<T> *array, usize capacity) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(array->size <= array->capacity);
    if (capacity <= array->capacity) return true;

    detail::remember_allocator(array);
    T *memory = any_resize_array(array->allocator, array->data, array->capacity, capacity);
    if (memory == nullptr) [[unlikely]] {
        return false;
    }

    array->data     = memory;
    array->capacity = capacity;
    return true;
}

template <Is_Trivial_Value T>
constexpr void reserve(Array<T> *array, usize capacity) noexcept {
    if (try_reserve(array, capacity)) [[likely]] {
        return;
    }
    NOSTD_PANIC("Array allocation failed!");
}

// Drops spare capacity. Size 0 frees the buffer and keeps the allocator.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Array<T> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(array->size <= array->capacity);
    if (array->capacity == array->size) return true;

    detail::remember_allocator(array);
    if (array->size == 0) {
        any_free_array(array->allocator, array->data);
        array->data     = nullptr;
        array->capacity = 0;
        return true;
    }

    T *memory = any_resize_array(array->allocator, array->data, array->capacity, array->size);
    if (memory == nullptr) [[unlikely]] {
        return false;
    }

    array->data     = memory;
    array->capacity = array->size;
    return true;
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Array<T> *array) noexcept {
    if (try_shrink_to_fit(array)) [[likely]] {
        return;
    }
    NOSTD_PANIC("Array allocation failed!");
}

template <Is_Trivial_Value T, usize N>
constexpr void resize(Array<T, N> *array, usize size) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if constexpr (N == 0) {
        if (size > array->capacity) reserve(array, grow_capacity(array->capacity, size, ARRAY_MIN_CAPACITY));
    } else if (size > N) [[unlikely]] {
        NOSTD_ASSERT(false, "New array size (%) exceeds capacity (%)!", size, N);
        NOSTD_PANIC("New array size exceeds capacity!");
    }
    if (size > array->size) fill(array->data + array->size, T{}, size - array->size);
    array->size = size;
}

namespace detail {

template <Is_Trivial_Value T, usize N>
constexpr void reserve_extra(::nostd::Array<T, N> *array, usize extra) noexcept {
    if constexpr (N == 0) {
        usize required = 0;
        if (!try_add(&required, array->size, extra)) [[unlikely]] {
            NOSTD_ASSERT(false, "Array size overflow: size (%) + extra (%)!", array->size, extra);
            NOSTD_PANIC("Array size overflow!");
        }

        if (required <= array->capacity) [[likely]] {
            return;
        }
        reserve(array, grow_capacity(array->capacity, required, ARRAY_MIN_CAPACITY));
    } else {
        NOSTD_ASSERT(array->size <= N, "Array size (%) exceeds capacity (%)!", array->size, N);
        if (extra > N - array->size) [[unlikely]] {
            NOSTD_ASSERT(false, "Cannot append '%' elements to the array (size: %, capacity: %)!", extra, array->size, N);
            NOSTD_PANIC("Cannot append elements to the array!");
        }
    }
}

} // namespace detail

// Both storage modes use only the space already available. A failed append writes nothing.
template <Is_Trivial_Value T, usize N>
constexpr bool try_append(Array<T, N> *array, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->size >= get_capacity(*array)) [[unlikely]] {
        return false;
    }

    array->data[array->size] = value;
    array->size += 1;
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_append(Array<T, N> *array, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);

    const usize capacity = get_capacity(*array);
    NOSTD_ASSERT(array->size <= capacity, "Array size (%) exceeds capacity (%)!", array->size, capacity);
    if (values.size == 0) return true;
    if (values.size > capacity - array->size || values.size > USIZE_MAX / sizeof(T)) [[unlikely]] {
        return false;
    }

    move(array->data + array->size, values.data, values.size);
    array->size += values.size;
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr void append(Array<T, N> *array, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (try_append(array, value)) [[likely]] {
        return;
    }
    if constexpr (N == 0) {
        // Growing can invalidate a reference into this array.
        const T saved = value;
        detail::reserve_extra(array, 1);
        array->data[array->size] = saved;
        array->size += 1;
    } else {
        NOSTD_ASSERT(false, "Array is already full (size: %)!", N);
        NOSTD_PANIC("Array is already full!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void append(Array<T, N> *array, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (try_append(array, values)) [[likely]] {
        return;
    }
    if constexpr (N == 0) {
        usize bytes = 0;
        if (!try_multiply(&bytes, values.size, sizeof(T))) [[unlikely]] {
            NOSTD_ASSERT(false, "Array count (%) is too large for element size (%)!", values.size, sizeof(T));
            NOSTD_PANIC("Array count is too large for element size!");
        }

        const bool aliases = elements_overlap(array->data, array->capacity, values.data, values.size);
        const usize offset = aliases ? static_cast<usize>(values.data - array->data) : 0;
        detail::reserve_extra(array, values.size);
        if (aliases) values.data = array->data + offset;
        move(array->data + array->size, values.data, values.size);
        array->size += values.size;
    } else {
        NOSTD_ASSERT(false, "Cannot append '%' elements to the array (size: %, capacity: %)!", values.size, array->size, N);
        NOSTD_PANIC("Cannot append elements to the array!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr T *append_uninitialized(Array<T, N> *array, usize count) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (count == 0) [[unlikely]] {
        return array->data + array->size;
    }

    detail::reserve_extra(array, count);
    T *result = array->data + array->size;
    array->size += count;
    return result;
}

template <Is_Trivial_Value T, usize N>
constexpr void insert(Array<T, N> *array, usize index, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index > array->size) [[unlikely]] {
        NOSTD_ASSERT(false, "Array index (%) is out of bounds (size: %)!", index, array->size);
        NOSTD_PANIC("Array index is out of bounds!");
    }

    const T saved = value;
    detail::reserve_extra(array, 1);
    shift(array->data + index, array->size - index, 1);
    array->data[index] = saved;
    array->size += 1;
}

template <Is_Trivial_Value T, usize N>
constexpr void insert(Array<T, N> *array, usize index, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index > array->size) [[unlikely]] {
        NOSTD_ASSERT(false, "Array index (%) is out of bounds (size: %)!", index, array->size);
        NOSTD_PANIC("Array index is out of bounds!");
    }
    if (values.size == 0) return;

    // Append first when the source would move during growth or shifting.
    if (index == array->size || elements_overlap(array->data, get_capacity(*array), values.data, values.size)) {
        append(array, values);
        detail::rotate_right(array->data + index, array->size - index, values.size);
        return;
    }
    detail::reserve_extra(array, values.size);
    move(array->data + index + values.size, array->data + index, array->size - index);
    copy(array->data + index, values.data, values.size);
    array->size += values.size;
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_insert(Array<T, N> *array, usize index, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index > array->size || array->size >= get_capacity(*array)) return false;

    insert(array, index, value);
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_insert(Array<T, N> *array, usize index, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index > array->size || values.size > get_capacity(*array) - array->size) return false;

    insert(array, index, values);
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_remove_ordered(Array<T, N> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index > array->size || count > array->size - index) return false;
    if (count == 0) return true;

    array->size -= count;
    move(array->data + index, array->data + index + count, array->size - index);
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr void remove_ordered(Array<T, N> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (!try_remove_ordered(array, index, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Array range (index: %, count: %) is out of bounds (size: %)!", index, count, array->size);
        NOSTD_PANIC("Array range is out of bounds!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_remove_unordered(Array<T, N> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index > array->size || count > array->size - index) return false;
    if (count == 0) return true;

    const usize tail  = array->size - index - count;
    const usize moved = tail < count ? tail : count;
    if (moved != 0) copy(array->data + index, array->data + array->size - moved, moved);
    array->size -= count;
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr void remove_unordered(Array<T, N> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (!try_remove_unordered(array, index, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Array range (index: %, count: %) is out of bounds (size: %)!", index, count, array->size);
        NOSTD_PANIC("Array range is out of bounds!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void remove(Array<T, N> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    remove_unordered(array, index, count);
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_remove(Array<T, N> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_remove_unordered(array, index, count);
}

template <Is_Trivial_Value T, usize N>
constexpr T pop(Array<T, N> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Array is empty!");
        NOSTD_PANIC("Array is empty!");
    }

    array->size -= 1;
    return array->data[array->size];
}

template <Is_Trivial_Value T, usize N>
constexpr void pop(Array<T, N> *array, usize count) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (!try_pop(array, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from array!", count);
        NOSTD_PANIC("Not enough elements in array!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr void pop(Array<T, N> *array, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);
    if (!try_pop(array, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from array!", output.size);
        NOSTD_PANIC("Not enough elements in array!");
    }
}

template <Is_Trivial_Value T, usize N>
constexpr auto try_pop(Array<T, N> *array) noexcept -> Array_Pop_Result<T> {
    NOSTD_ASSERT(array != nullptr);
    if (array->size == 0) return {};
    return {
        .value = pop(array),
        .popped = true
    };
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop(Array<T, N> *array, usize count) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (count > array->size) return false;

    array->size -= count;
    return true;
}

template <Is_Trivial_Value T, usize N>
constexpr bool try_pop(Array<T, N> *array, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > array->size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop(array);
    }
    return true;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &min(const Array<T, N> &array) noexcept {
    return min(array.data, array.size);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T &max(const Array<T, N> &array) noexcept {
    return max(array.data, array.size);
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr usize count(const Array<T, N> &array, const U &value) noexcept {
    return count(array.data, array.size, value);
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator==(
        const Array<T, N> &left,
        const Array<U, M> &right) noexcept {
    return ranges_equal(left.data, left.size, right.data, right.size);
}

template <Is_Trivial_Value T, usize N, Is_Trivial_Value U, usize M>
[[nodiscard]] constexpr bool operator!=(
        const Array<T, N> &left,
        const Array<U, M> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_empty(const Array<T, N> &array) noexcept {
    return array.size == 0;
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] constexpr bool is_full(const Array<T, N> &array) noexcept {
    return array.size >= N;
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr bool contains(const Array<T, N> &array, const U &needle) noexcept {
    return contains(array.data, array.size, needle);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *try_get(Array<T, N> *array, usize index) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index >= array->size) return nullptr;
    if constexpr (N == 0) NOSTD_ASSERT(array->data != nullptr);

    return array->data + index;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *try_get(const Array<T, N> &array, usize index) noexcept {
    if (index >= array.size) return nullptr;
    if constexpr (N == 0) NOSTD_ASSERT(array.data != nullptr);
    return array.data + index;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_first(Array<T, N> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_get(array, 0);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_first(const Array<T, N> &array) noexcept {
    return try_get(array, 0);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *get_last(Array<T, N> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->size == 0) return nullptr;
    return array->data + array->size - 1;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *get_last(const Array<T, N> &array) noexcept {
    if (array.size == 0) return nullptr;
    return array.data + array.size - 1;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr usize get_capacity(const Array<T, N> &array) noexcept {
    if constexpr (N == 0) {
        return array.capacity;
    } else {
        return N;
    }
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(Array<T, N> *array) noexcept -> Slice<T> {
    NOSTD_ASSERT(array != nullptr);
    return *array;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr auto to_slice(const Array<T, N> &array) noexcept -> Slice<const T> {
    return array;
}

template <Is_Trivial_Value T, usize N, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Array<T, N> &array, const U &needle) noexcept {
    const Slice<const T> view = array;
    return find_index(view, needle);
}

// Range-for requires begin() and end() to take the range by reference.
template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *begin(Array<T, N> &array) noexcept {
    if constexpr (N == 0) NOSTD_ASSERT(array.data != nullptr || array.size == 0);
    return array.data;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *begin(const Array<T, N> &array) noexcept {
    if constexpr (N == 0) NOSTD_ASSERT(array.data != nullptr || array.size == 0);
    return array.data;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr T *end(Array<T, N> &array) noexcept {
    if constexpr (N == 0) NOSTD_ASSERT(array.data != nullptr || array.size == 0);
    return array.data + array.size;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr const T *end(const Array<T, N> &array) noexcept {
    if constexpr (N == 0) NOSTD_ASSERT(array.data != nullptr || array.size == 0);
    return array.data + array.size;
}

template <Is_Trivial_Value T, usize N>
constexpr void sort(Array<T, N> *array, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    sort(array->data, array->size, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Array<T, N> *array, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    sort(array->data, array->size, less, allocator);
}

template <Is_Trivial_Value T, usize N>
constexpr void stable_sort(Array<T, N> *array, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    stable_sort(array->data, array->size, allocator);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Array<T, N> *array, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    stable_sort(array->data, array->size, less, allocator);
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr bool is_sorted(const Array<T, N> &array) noexcept {
    return is_sorted(array.data, array.size);
}

template <Is_Trivial_Value T, usize N, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(const Array<T, N> &array, const Less &less) noexcept {
    return is_sorted(array.data, array.size, less);
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Array<T, N> &value) noexcept {
    format_array(buffer, value.data, value.size);
}

// The occupied elements, not the capacity or the allocator.
template <Is_Trivial_Value T, usize N>
[[nodiscard]] constexpr u64 hash(const Array<T, N> &array) noexcept {
    return hash_range<const T>(array);
}

} // namespace nostd
