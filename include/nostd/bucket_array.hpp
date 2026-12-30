#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/bit_set.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

struct Bucket_Locator {
    usize bucket_index = 0;
    usize slot_index   = 0;
};

template <Is_Trivial_Value T>
struct Bucket {
    T *data          = nullptr;
    usize next_free  = 0;
    usize first_free = 0;
    usize size       = 0;
};

// Growth preserves element addresses. Removal invalidates the slot and its
// locator. Sorting reorders values in occupied slots without moving the slots.
// A flat index is bucket_index * bucket_size + slot_index. Holes count toward
// indices, so a live index can be greater than or equal to size.
template <Is_Trivial_Value T>
struct Bucket_Array {
    const usize bucket_size  = 64;
    Array<Bucket<T>> buckets;
    Dynamic_Bit_Set occupied;
    // Free bucket links store index + 1 so the metadata array can move.
    usize first_free = 0;
    usize size       = 0;

    [[nodiscard]] constexpr T &operator[](usize index) noexcept;
    [[nodiscard]] constexpr const T &operator[](usize index) const noexcept;
    [[nodiscard]] constexpr T &operator[](Bucket_Locator locator) noexcept;
    [[nodiscard]] constexpr const T &operator[](Bucket_Locator locator) const noexcept;
};

template <Is_Trivial_Value T>
struct Bucket_Array_Pop_Result {
    T value     = {};
    bool popped = false;
};

template <typename T>
struct Bucket_Array_Iterator {
    const Bucket_Array<Remove_Const_Type<T>> *array = nullptr;
    Bucket_Locator locator;
};

template <Is_Trivial_Value T>
constexpr void init(Bucket_Array<T> *array, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(array->bucket_size > 0, "Bucket size must be greater than 0!");

    init(&array->buckets, 0, allocator);
    init(&array->occupied, 0, allocator);
}

template <Is_Trivial_Value T>
constexpr void destroy(Bucket_Array<T> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);

    for (const auto &bucket : array->buckets) {
        any_free_array(array->buckets.allocator, bucket.data);
    }
    destroy(&array->buckets);
    destroy(&array->occupied);
    array->first_free = 0;
    array->size       = 0;
}

template <Is_Trivial_Value T>
constexpr void clear(Bucket_Array<T> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);

    reset(&array->occupied);
    array->first_free = 0;
    array->size       = 0;
    for (usize index = array->buckets.size; index > 0; index -= 1) {
        auto *bucket = &array->buckets[index - 1];
        bucket->size       = 0;
        bucket->first_free = 0;
        bucket->next_free  = array->first_free;
        array->first_free  = index;
    }
}

template <Is_Trivial_Value T>
constexpr void fill(Bucket_Array<T> *array, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(array->bucket_size > 0);

    for (usize bucket_index = 0; bucket_index < array->buckets.size; bucket_index += 1) {
        const usize base = bucket_index * array->bucket_size;
        auto &bucket     = array->buckets[bucket_index];
        for (usize slot_index = 0; slot_index < array->bucket_size; slot_index += 1) {
            if (array->occupied[base + slot_index]) bucket.data[slot_index] = value;
        }
    }
}

// Capacity counts element slots, rounded up to whole buckets.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Bucket_Array<T> *array, usize capacity) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (capacity <= array->occupied.size) return true;
    if (array->bucket_size == 0) return false;

    const usize count = 1 + (capacity - 1) / array->bucket_size;
    usize slots       = 0;
    if (!try_multiply(&slots, count, array->bucket_size) || slots > USIZE_MAX / sizeof(T)) return false;

    auto *buckets = &array->buckets;
    if (count > buckets->capacity) {
        const usize grown = grow_capacity(buckets->capacity, count, ARRAY_MIN_CAPACITY);
        if (grown > USIZE_MAX / sizeof(Bucket<T>) || !try_reserve(buckets, grown)) return false;
    }
    const usize bits = get_capacity(array->occupied);
    if (slots > bits) {
        const usize grown = grow_capacity(bits, slots, ARRAY_MIN_CAPACITY * 8);
        if (!try_reserve(&array->occupied, grown)) return false;
    }

    // Link new buckets only after every allocation succeeds.
    const usize start = buckets->size;
    for (usize index = start; index < count; index += 1) {
        T *data = any_allocate_array<T>(buckets->allocator, array->bucket_size);
        if (data == nullptr) [[unlikely]] {
            while (buckets->size > start) {
                any_free_array(buckets->allocator, pop(buckets).data);
            }
            return false;
        }
        append(buckets, Bucket<T>{.data = data, .next_free = index + 1 < count ? index + 2 : 0});
    }

    resize(&array->occupied, slots);
    usize *link = &array->first_free;
    while (*link != 0) {
        link = &(*buckets)[*link - 1].next_free;
    }
    *link = start + 1;
    return true;
}

template <Is_Trivial_Value T>
constexpr void reserve(Bucket_Array<T> *array, usize capacity) noexcept {
    if (try_reserve(array, capacity)) [[likely]] {
        return;
    }
    if (array->bucket_size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket size must be greater than 0!");
        NOSTD_PANIC("Bucket size must be greater than 0!");
    }
    NOSTD_PANIC("Bucket allocation failed!");
}

template <typename T>
concept Is_Bucket_Output = Is_Same<T, Bucket_Locator *> || Is_Same<T, usize *> || Is_Same<T, decltype(nullptr)>;

namespace detail {

template <Is_Trivial_Value T>
constexpr T *occupy_bucket_slot(Bucket_Array<T> *array, Bucket_Locator locator, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);

    auto *bucket = &array->buckets[locator.bucket_index];
    bucket->data[locator.slot_index] = value;
    set_bit(&array->occupied, locator.bucket_index * array->bucket_size + locator.slot_index);
    if (bucket->first_free == locator.slot_index) bucket->first_free += 1;
    bucket->size += 1;
    array->size += 1;
    if (bucket->size == array->bucket_size) {
        // Explicit insertion can fill a bucket anywhere in the free list.
        usize *link = &array->first_free;
        while (*link != locator.bucket_index + 1) {
            link = &array->buckets[*link - 1].next_free;
        }
        *link = bucket->next_free;
    }
    return &bucket->data[locator.slot_index];
}

} // namespace detail

template <Is_Trivial_Value T, Is_Bucket_Output Output = Bucket_Locator *>
constexpr T *append(Bucket_Array<T> *array, const T &value, Output output = nullptr) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (array->first_free == 0) reserve(array, checked_add(array->size, usize{1}));

    const usize index = array->first_free - 1;
    const usize base  = index * array->bucket_size;
    auto *bucket      = &array->buckets[index];
    usize slot        = bucket->first_free;
    while (slot < array->bucket_size && array->occupied[base + slot]) slot += 1;
    if (slot >= array->bucket_size) [[unlikely]] {
        NOSTD_PANIC("Bucket has no free slot!");
        return nullptr;
    }
    bucket->first_free = slot;
    T *result = detail::occupy_bucket_slot(array, {index, slot}, value);
    if constexpr (Is_Same<Output, Bucket_Locator *>) {
        if (output != nullptr) *output = {index, slot};
    } else if constexpr (Is_Same<Output, usize *>) {
        if (output != nullptr) *output = base + slot;
    }
    return result;
}

template <Is_Trivial_Value T>
constexpr void append(Bucket_Array<T> *array, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(values.data != nullptr || values.size == 0);

    reserve(array, checked_add(array->size, values.size));
    for (usize index = 0; index < values.size; index += 1) {
        append(array, values.data[index]);
    }
}

template <Is_Trivial_Value T, Is_Bucket_Output Output = Bucket_Locator *>
constexpr T *try_append(Bucket_Array<T> *array, const T &value, Output output = nullptr) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->first_free == 0) return nullptr;
    return append(array, value, output);
}

template <Is_Trivial_Value T>
constexpr bool try_append(Bucket_Array<T> *array, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(values.data != nullptr || values.size == 0);

    if (values.size > array->occupied.size - array->size) return false;
    append(array, values);
    return true;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_valid(const Bucket_Array<T> &array, Bucket_Locator locator) noexcept {
    return locator.bucket_index < array.buckets.size && locator.slot_index < array.bucket_size &&
            array.occupied[locator.bucket_index * array.bucket_size + locator.slot_index];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_valid(const Bucket_Array<T> &array, usize index) noexcept {
    return index < array.occupied.size && array.occupied[index];
}

// Insert into a vacant slot without changing any live locator.
template <Is_Trivial_Value T>
constexpr T *try_insert(Bucket_Array<T> *array, Bucket_Locator locator, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (locator.bucket_index >= array->buckets.size || locator.slot_index >= array->bucket_size) return nullptr;
    if (array->occupied[locator.bucket_index * array->bucket_size + locator.slot_index]) return nullptr;
    return detail::occupy_bucket_slot(array, locator, value);
}

template <Is_Trivial_Value T>
constexpr T *try_insert(Bucket_Array<T> *array, usize index, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (index >= array->occupied.size) return nullptr;
    return try_insert(array, {index / array->bucket_size, index % array->bucket_size}, value);
}

template <Is_Trivial_Value T>
constexpr T *insert(Bucket_Array<T> *array, Bucket_Locator locator, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (locator.bucket_index == array->buckets.size && locator.slot_index == 0) {
        reserve(array, checked_add(array->occupied.size, usize{1}));
    }
    T *result = try_insert(array, locator, value);
    if (result == nullptr) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket array slot (%, %) is not available!", locator.bucket_index, locator.slot_index);
        NOSTD_PANIC("Bucket array slot is not available!");
    }
    return result;
}

template <Is_Trivial_Value T>
constexpr T *insert(Bucket_Array<T> *array, usize index, const T &value) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->bucket_size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket size must be greater than 0!");
        NOSTD_PANIC("Bucket size must be greater than 0!");
    }

    return insert(array, {index / array->bucket_size, index % array->bucket_size}, value);
}

template <Is_Trivial_Value T>
constexpr bool try_insert(Bucket_Array<T> *array, usize index, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (index > array->occupied.size || values.size > array->occupied.size - index) return false;
    for (usize offset = 0; offset < values.size; offset += 1) {
        if (array->occupied[index + offset]) return false;
    }
    for (usize offset = 0; offset < values.size; offset += 1) {
        insert(array, index + offset, values[offset]);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr bool try_insert(Bucket_Array<T> *array, Bucket_Locator locator, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (locator.bucket_index >= array->buckets.size || locator.slot_index >= array->bucket_size) return false;
    return try_insert(array, locator.bucket_index * array->bucket_size + locator.slot_index, values);
}

template <Is_Trivial_Value T>
constexpr void insert(Bucket_Array<T> *array, usize index, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (index <= array->occupied.size) {
        reserve(array, checked_add(index, values.size));
        if (try_insert(array, index, values)) return;
    }
    NOSTD_ASSERT(false, "Bucket array range (index: %, count: %) is not available!", index, values.size);
    NOSTD_PANIC("Bucket array range is not available!");
}

template <Is_Trivial_Value T>
constexpr void insert(Bucket_Array<T> *array, Bucket_Locator locator, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (locator.bucket_index > array->buckets.size || locator.slot_index >= array->bucket_size ||
            (locator.bucket_index == array->buckets.size && locator.slot_index != 0)) [[unlikely]] {
        NOSTD_ASSERT(false, "Invalid bucket array slot (%, %)!", locator.bucket_index, locator.slot_index);
        NOSTD_PANIC("Invalid bucket array slot!");
    }
    insert(array, locator.bucket_index * array->bucket_size + locator.slot_index, values);
}

namespace detail {

template <Is_Trivial_Value T>
constexpr void release_bucket_slot(Bucket_Array<T> *array, Bucket_Locator locator) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(is_valid(*array, locator));

    auto *bucket = &array->buckets[locator.bucket_index];
    if (bucket->size == array->bucket_size) {
        bucket->next_free = array->first_free;
        array->first_free = locator.bucket_index + 1;
    }
    set_bit(&array->occupied, locator.bucket_index * array->bucket_size + locator.slot_index, false);
    if (locator.slot_index < bucket->first_free) bucket->first_free = locator.slot_index;
    bucket->size -= 1;
    array->size -= 1;
}

} // namespace detail

template <Is_Trivial_Value T>
constexpr bool try_remove_unordered(Bucket_Array<T> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (index > array->occupied.size || count > array->occupied.size - index) return false;
    for (usize offset = 0; offset < count; offset += 1) {
        if (!array->occupied[index + offset]) return false;
    }
    for (usize offset = 0; offset < count; offset += 1) {
        const usize slot = index + offset;
        detail::release_bucket_slot(array, {slot / array->bucket_size, slot % array->bucket_size});
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr bool try_remove_unordered(
        Bucket_Array<T> *array,
        Bucket_Locator locator,
        usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (count == 1) {
        if (!is_valid(*array, locator)) return false;
        detail::release_bucket_slot(array, locator);
        return true;
    }
    if (locator.bucket_index >= array->buckets.size || locator.slot_index >= array->bucket_size) return false;
    return try_remove_unordered(array, locator.bucket_index * array->bucket_size + locator.slot_index, count);
}

template <Is_Trivial_Value T>
constexpr void remove_unordered(
        Bucket_Array<T> *array,
        Bucket_Locator locator,
        usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (!try_remove_unordered(array, locator, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket array slot (%, %) is not occupied!", locator.bucket_index, locator.slot_index);
        NOSTD_PANIC("Bucket array slot is not occupied!");
    }
}

template <Is_Trivial_Value T>
constexpr void remove_unordered(Bucket_Array<T> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (!try_remove_unordered(array, index, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket array index (%) is not occupied!", index);
        NOSTD_PANIC("Bucket array index is not occupied!");
    }
}

// Leaving a hole preserves both iteration order and every other locator.
template <Is_Trivial_Value T>
constexpr bool try_remove_ordered(
        Bucket_Array<T> *array,
        Bucket_Locator locator,
        usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_remove_unordered(array, locator, count);
}

template <Is_Trivial_Value T>
constexpr bool try_remove_ordered(Bucket_Array<T> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_remove_unordered(array, index, count);
}

template <Is_Trivial_Value T>
constexpr void remove_ordered(Bucket_Array<T> *array, Bucket_Locator locator, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    remove_unordered(array, locator, count);
}

template <Is_Trivial_Value T>
constexpr void remove_ordered(Bucket_Array<T> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    remove_unordered(array, index, count);
}

template <Is_Trivial_Value T>
constexpr bool try_remove(Bucket_Array<T> *array, Bucket_Locator locator, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_remove_unordered(array, locator, count);
}

template <Is_Trivial_Value T>
constexpr bool try_remove(Bucket_Array<T> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_remove_unordered(array, index, count);
}

template <Is_Trivial_Value T>
constexpr void remove(Bucket_Array<T> *array, Bucket_Locator locator, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    remove_unordered(array, locator, count);
}

template <Is_Trivial_Value T>
constexpr void remove(Bucket_Array<T> *array, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(array != nullptr);
    remove_unordered(array, index, count);
}

// Pop the last element in iteration order, skipping holes and empty buckets.
template <Is_Trivial_Value T>
constexpr T pop(Bucket_Array<T> *array) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket array is empty!");
        NOSTD_PANIC("Bucket array is empty!");
    }

    auto last = end(*array);
    --last;
    T value = *last;
    remove(array, last.locator);
    return value;
}

template <Is_Trivial_Value T>
constexpr auto try_pop(Bucket_Array<T> *array) noexcept -> Bucket_Array_Pop_Result<T> {
    NOSTD_ASSERT(array != nullptr);
    if (array->size == 0) return {};
    return {
        .value = pop(array),
        .popped = true
    };
}

template <Is_Trivial_Value T>
constexpr bool try_pop(Bucket_Array<T> *array, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > array->size) return false;
    auto last = end(*array);
    for (usize index = 0; index < output.size; index += 1) {
        --last;
        output.data[index] = *last;
        detail::release_bucket_slot(array, last.locator);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void pop(Bucket_Array<T> *array, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(array != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);
    if (!try_pop(array, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from bucket array!", output.size);
        NOSTD_PANIC("Not enough elements in bucket array!");
    }
}

template <Is_Trivial_Value T>
constexpr bool try_pop(Bucket_Array<T> *array, usize count) noexcept {
    NOSTD_ASSERT(array != nullptr);

    if (count > array->size) return false;
    auto last = end(*array);
    for (usize index = 0; index < count; index += 1) {
        --last;
        detail::release_bucket_slot(array, last.locator);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void pop(Bucket_Array<T> *array, usize count) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (!try_pop(array, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from bucket array!", count);
        NOSTD_PANIC("Not enough elements in bucket array!");
    }
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *try_get(const Bucket_Array<T> &array, Bucket_Locator locator) noexcept {
    if (!is_valid(array, locator)) return nullptr;
    return &array.buckets[locator.bucket_index].data[locator.slot_index];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *try_get(const Bucket_Array<T> &array, usize index) noexcept {
    if (!is_valid(array, index)) return nullptr;
    return &array.buckets[index / array.bucket_size].data[index % array.bucket_size];
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *try_get(Bucket_Array<T> *array, Bucket_Locator locator) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return const_cast<T *>(try_get(*array, locator));
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *try_get(Bucket_Array<T> *array, usize index) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return const_cast<T *>(try_get(*array, index));
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *find(const Bucket_Array<T> &array, Bucket_Locator locator) noexcept {
    return try_get(array, locator);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *find(Bucket_Array<T> *array, Bucket_Locator locator) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_get(array, locator);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *find(const Bucket_Array<T> &array, usize index) noexcept {
    return try_get(array, index);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *find(Bucket_Array<T> *array, usize index) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_get(array, index);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *try_find(const Bucket_Array<T> &array, Bucket_Locator locator) noexcept {
    return try_get(array, locator);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *try_find(Bucket_Array<T> *array, Bucket_Locator locator) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_get(array, locator);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *try_find(const Bucket_Array<T> &array, usize index) noexcept {
    return try_get(array, index);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *try_find(Bucket_Array<T> *array, usize index) noexcept {
    NOSTD_ASSERT(array != nullptr);
    return try_get(array, index);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &Bucket_Array<T>::operator[](usize index) const noexcept {
    const T *value = try_get(*this, index);
    if (value == nullptr) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket array index (%) is not occupied!", index);
        NOSTD_PANIC("Bucket array index is not occupied!");
    }
    return *value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T &Bucket_Array<T>::operator[](usize index) noexcept {
    const Bucket_Array &array = *this;
    return const_cast<T &>(array[index]);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &Bucket_Array<T>::operator[](Bucket_Locator locator) const noexcept {
    const T *value = try_get(*this, locator);
    if (value == nullptr) [[unlikely]] {
        NOSTD_ASSERT(false, "Bucket array slot (%, %) is not occupied!", locator.bucket_index, locator.slot_index);
        NOSTD_PANIC("Bucket array slot is not occupied!");
    }
    return *value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T &Bucket_Array<T>::operator[](Bucket_Locator locator) noexcept {
    const Bucket_Array &array = *this;
    return const_cast<T &>(array[locator]);
}

namespace detail {

template <typename T>
constexpr void skip_empty_slots(Bucket_Array_Iterator<T> *iterator) noexcept {
    const auto *array = iterator->array;
    auto *locator     = &iterator->locator;
    while (locator->bucket_index < array->buckets.size) {
        if (array->buckets[locator->bucket_index].size != 0) {
            const usize base = locator->bucket_index * array->bucket_size;
            while (locator->slot_index < array->bucket_size) {
                if (array->occupied[base + locator->slot_index]) return;
                locator->slot_index += 1;
            }
        }
        locator->bucket_index += 1;
        locator->slot_index = 0;
    }
}

} // namespace detail

template <typename T>
constexpr auto operator++(Bucket_Array_Iterator<T> &iterator) noexcept -> Bucket_Array_Iterator<T> & {
    NOSTD_ASSERT(iterator.array != nullptr && iterator.locator.bucket_index < iterator.array->buckets.size);

    iterator.locator.slot_index += 1;
    detail::skip_empty_slots(&iterator);
    return iterator;
}

template <typename T>
constexpr auto operator++(Bucket_Array_Iterator<T> &iterator, int) noexcept -> Bucket_Array_Iterator<T> {
    auto previous = iterator;
    ++iterator;
    return previous;
}

template <typename T>
constexpr auto operator--(Bucket_Array_Iterator<T> &iterator) noexcept -> Bucket_Array_Iterator<T> & {
    const auto *array = iterator.array;
    NOSTD_ASSERT(array != nullptr);

    auto *locator     = &iterator.locator;
    while (locator->bucket_index != 0 || locator->slot_index != 0) {
        if (locator->slot_index == 0) {
            locator->bucket_index -= 1;
            locator->slot_index = array->bucket_size;
        }
        if (array->buckets[locator->bucket_index].size == 0) {
            locator->slot_index = 0;
            continue;
        }
        locator->slot_index -= 1;
        if (array->occupied[locator->bucket_index * array->bucket_size + locator->slot_index]) return iterator;
    }
    NOSTD_ASSERT(false, "Cannot decrement the first bucket array iterator!");
    return iterator;
}

template <typename T>
constexpr auto operator--(Bucket_Array_Iterator<T> &iterator, int) noexcept -> Bucket_Array_Iterator<T> {
    const auto previous = iterator;
    --iterator;
    return previous;
}

template <typename T>
constexpr auto operator+=(
        Bucket_Array_Iterator<T> &iterator,
        ssize offset) noexcept -> Bucket_Array_Iterator<T> & {
    while (offset > 0) {
        ++iterator;
        offset -= 1;
    }
    while (offset < 0) {
        --iterator;
        offset += 1;
    }
    return iterator;
}

template <typename T>
constexpr auto operator-=(
        Bucket_Array_Iterator<T> &iterator,
        ssize offset) noexcept -> Bucket_Array_Iterator<T> & {
    while (offset > 0) {
        --iterator;
        offset -= 1;
    }
    while (offset < 0) {
        ++iterator;
        offset += 1;
    }
    return iterator;
}

template <typename T>
[[nodiscard]] constexpr auto operator+(
        Bucket_Array_Iterator<T> iterator,
        ssize offset) noexcept -> Bucket_Array_Iterator<T> {
    iterator += offset;
    return iterator;
}

template <typename T>
[[nodiscard]] constexpr auto operator-(
        Bucket_Array_Iterator<T> iterator,
        ssize offset) noexcept -> Bucket_Array_Iterator<T> {
    iterator -= offset;
    return iterator;
}

template <typename T>
[[nodiscard]] constexpr T &operator*(const Bucket_Array_Iterator<T> &iterator) noexcept {
    const auto locator = iterator.locator;
    NOSTD_ASSERT(iterator.array != nullptr && locator.bucket_index < iterator.array->buckets.size);
    return iterator.array->buckets[locator.bucket_index].data[locator.slot_index];
}

template <typename T>
[[nodiscard]] constexpr bool operator==(
        const Bucket_Array_Iterator<T> &left,
        const Bucket_Array_Iterator<T> &right) noexcept {
    return left.array == right.array && left.locator.bucket_index == right.locator.bucket_index &&
            left.locator.slot_index == right.locator.slot_index;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto begin(Bucket_Array<T> &array) noexcept -> Bucket_Array_Iterator<T> {
    Bucket_Array_Iterator<T> iterator = {.array = &array, .locator = {}};
    detail::skip_empty_slots(&iterator);
    return iterator;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto begin(const Bucket_Array<T> &array) noexcept
        -> Bucket_Array_Iterator<const T> {
    Bucket_Array_Iterator<const T> iterator = {.array = &array, .locator = {}};
    detail::skip_empty_slots(&iterator);
    return iterator;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto end(Bucket_Array<T> &array) noexcept -> Bucket_Array_Iterator<T> {
    return  {
        .array = &array,
        .locator = {
            .bucket_index = array.buckets.size,
            .slot_index = 0}
    };
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto end(const Bucket_Array<T> &array) noexcept -> Bucket_Array_Iterator<const T> {
    return  {
        .array = &array,
        .locator = {
            .bucket_index = array.buckets.size,
            .slot_index = 0}
    };
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &min(const Bucket_Array<T> &array) noexcept {
    static_assert(Is_Less_Comparable<T>, "min() expects the element type to support <!");
    if (array.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "min() expects a non-empty range (size: %)!", array.size);
        NOSTD_PANIC("min() expects a non-empty range!");
    }

    auto iterator    = begin(array);
    const auto limit = end(array);
    const T *best    = &*iterator;
    for (++iterator; iterator != limit; ++iterator) {
        if (*iterator < *best) best = &*iterator;
    }
    return *best;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &max(const Bucket_Array<T> &array) noexcept {
    static_assert(Is_Less_Comparable<T>, "max() expects the element type to support <!");
    if (array.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "max() expects a non-empty range (size: %)!", array.size);
        NOSTD_PANIC("max() expects a non-empty range!");
    }

    auto iterator    = begin(array);
    const auto limit = end(array);
    const T *best    = &*iterator;
    for (++iterator; iterator != limit; ++iterator) {
        if (*best < *iterator) best = &*iterator;
    }
    return *best;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr usize count(const Bucket_Array<T> &array, const U &value) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "count() expects the element types to support ==!");

    usize found = 0;
    for (const T &item : array) {
        if (Default_Equal{}(item, value)) found += 1;
    }
    return found;
}

// The result is a flat slot index, as used by operator[] and try_get.
template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr Find_Index find_index(const Bucket_Array<T> &array, const U &needle) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "find_index() expects the element types to support ==!");

    const auto limit = end(array);
    for (auto iterator = begin(array); iterator != limit; ++iterator) {
        if (Default_Equal{}(*iterator, needle)) {
            return {
                .index = iterator.locator.bucket_index * array.bucket_size + iterator.locator.slot_index,
                .found = true
            };
        }
    }
    return {};
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool operator==(const Bucket_Array<T> &left, const Bucket_Array<T> &right) noexcept {
    static_assert(Is_Equal_Comparable<T, T>, "Bucket_Array equality requires comparable elements!");
    if (left.size != right.size) return false;

    auto other = begin(right);
    for (const T &value : left) {
        if (!(value == *other)) return false;
        ++other;
    }
    return true;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_empty(const Bucket_Array<T> &array) noexcept {
    return array.size == 0;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_full(const Bucket_Array<T> &array) noexcept {
    return array.first_free == 0;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr bool contains(const Bucket_Array<T> &array, const U &needle) noexcept {
    return find_index(array, needle).found;
}

namespace detail {

template <bool Stable, Is_Trivial_Value T, typename... Args>
constexpr void sort_buckets(Bucket_Array<T> *array, const Args &...args) noexcept {
    NOSTD_ASSERT(array != nullptr);
    if (array->size <= 1) return;

    ::nostd::Array<T> values;
    init(&values, array->size, array->buckets.allocator);
    for (const T &value : *array) {
        append(&values, value);
    }
    if constexpr (Stable) stable_sort(&values, args...);
    else                  sort(&values, args...);
    usize index = 0;
    for (T &value : *array) {
        value = values[index++];
    }
    destroy(&values);
}

} // namespace detail

template <Is_Trivial_Value T>
constexpr void sort(Bucket_Array<T> *array, Allocator allocator = get_allocator()) noexcept {
    detail::sort_buckets<false>(array, allocator);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Bucket_Array<T> *array, const Less &less, Allocator allocator = get_allocator()) noexcept {
    detail::sort_buckets<false>(array, less, allocator);
}

template <Is_Trivial_Value T>
constexpr void stable_sort(Bucket_Array<T> *array, Allocator allocator = get_allocator()) noexcept {
    detail::sort_buckets<true>(array, allocator);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Bucket_Array<T> *array, const Less &less, Allocator allocator = get_allocator()) noexcept {
    detail::sort_buckets<true>(array, less, allocator);
}

template <Is_Trivial_Value T, typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(const Bucket_Array<T> &array, const Less &less = {}) noexcept {
    const T *previous = nullptr;
    for (const T &value : array) {
        if (previous != nullptr && less(value, *previous)) return false;
        previous = &value;
    }
    return true;
}

template <Is_Character Char, Is_Trivial_Value T>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Bucket_Array<T> &array) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    usize index = 0;
    for (const T &value : array) {
        if (index++ != 0) append_ascii(buffer, ", ");
        format_argument(buffer, value);
    }
    append(buffer, static_cast<Char>(']'));
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u64 hash(const Bucket_Array<T> &array) noexcept {
    if constexpr (Is_Character<T> || (sizeof(T) == 1 && (Is_Integer<T> || Is_Bool<T>))) {
        u64 result = FNV_64_OFFSET_BIAS;
        for (const T &value : array) {
            result = detail::hash_units<detail::Byte_Hash_Kind::FNV1A_64, const T>({&value, 1}, result);
        }
        return result;
    } else {
        u64 result = knuth_hash(static_cast<u64>(array.size));
        for (const T &value : array) {
            result = combine_hashes(result, hash(value));
        }
        return result;
    }
}

} // namespace nostd
