#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

template <usize N>
struct Bit_Set {
    static_assert(N > 0, "Bit_Set size must be greater than 0!");

    static constexpr usize BIT_COUNT   = N;
    static constexpr usize BYTE_COUNT  = N / 8 + (N % 8 != 0);
    static constexpr u8 LAST_BYTE_MASK = static_cast<u8>(0xFFu >> ((8 - N % 8) % 8));

    u8 bytes[BYTE_COUNT]            = {};
    static constexpr usize size     = BIT_COUNT;
    static constexpr usize capacity = BIT_COUNT;

    [[nodiscard]] constexpr bool operator[](usize index) const noexcept;
};

struct Dynamic_Bit_Set {
    Array<u8> bytes;
    usize size = 0;

    [[nodiscard]] constexpr bool operator[](usize index) const noexcept;
};

template <usize N>
struct Bit_Iterator {
    const Bit_Set<N> *set = nullptr;
    usize index           = 0;
};

struct Dynamic_Bit_Iterator {
    const Dynamic_Bit_Set *set = nullptr;
    usize index                = 0;
};

namespace detail {

[[nodiscard]] constexpr usize bit_byte_count(usize size) noexcept {
    return size / 8 + (size % 8 != 0);
}

[[nodiscard]] constexpr usize bit_capacity(usize byte_capacity) noexcept {
    return byte_capacity > USIZE_MAX / 8 ? USIZE_MAX : byte_capacity * 8;
}

[[nodiscard]] constexpr u8 bit_last_mask(usize size) noexcept {
    return static_cast<u8>(0xFFu >> ((8 - size % 8) % 8));
}

[[nodiscard]] constexpr bool check_bit_index(usize index, usize size) noexcept {
    if (index >= size) [[unlikely]] {
        NOSTD_ASSERT(false, "Bit_Set index (%) is out of bounds (size: %)!", index, size);
        NOSTD_PANIC("Bit_Set index is out of bounds!");
        return false;
    }
    return true;
}

[[nodiscard]] constexpr bool are_bit_sets_equal(const u8 *left, const u8 *right, usize size) noexcept {
    if (size == 0) return true;
    const usize last_byte = bit_byte_count(size) - 1;
    for (usize index = 0; index < last_byte; index += 1) {
        if (left[index] != right[index]) return false;
    }
    return ((left[last_byte] ^ right[last_byte]) & bit_last_mask(size)) == 0;
}

[[nodiscard]] constexpr usize count_set_bits(const u8 *bytes, usize size) noexcept {
    const usize byte_count = bit_byte_count(size);
    usize count = 0;
    for (usize index = 0; index < byte_count; index += 1) {
        u32 value = bytes[index];
        if (index + 1 == byte_count) value &= bit_last_mask(size);
        while (value != 0) {
            value &= value - 1;
            count += 1;
        }
    }
    return count;
}

[[nodiscard]] constexpr bool contains_bit(const u8 *bytes, usize size, bool value) noexcept {
    if (size == 0) return false;

    const usize last_byte = bit_byte_count(size) - 1;
    const u8 uniform      = value ? 0 : 0xFF;
    for (usize index = 0; index < last_byte; index += 1) {
        if (bytes[index] != uniform) return true;
    }
    return ((bytes[last_byte] ^ uniform) & bit_last_mask(size)) != 0;
}

constexpr void sort_bits(u8 *bytes, usize size, bool descending) noexcept {
    const usize ones  = count_set_bits(bytes, size);
    const usize split = descending ? ones : size - ones;
    const usize count = bit_byte_count(size);
    for (usize index = 0; index < count; index += 1) {
        u8 mask = index < split / 8 ? 0xFF : 0;
        if (index == split / 8) mask = static_cast<u8>((1u << (split % 8)) - 1);
        bytes[index] = descending ? mask : static_cast<u8>(~mask);
    }
    if (size % 8 != 0) bytes[count - 1] &= bit_last_mask(size);
}

template <typename Less>
[[nodiscard]] constexpr bool are_bits_sorted(const u8 *bytes, usize size, const Less &less) noexcept {
    for (usize index = 1; index < size; index += 1) {
        const bool current  = (bytes[index / 8] & (1u << (index % 8))) != 0;
        const bool previous = (bytes[(index - 1) / 8] & (1u << ((index - 1) % 8))) != 0;
        if (less(current, previous)) return false;
    }
    return true;
}

template <Is_Character Char>
constexpr void format_bits(Basic_Format_Buffer<Char> *buffer, const u8 *bytes, usize size) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    for (usize index = 0; index < size; index += 1) {
        if (index > 0) append_ascii(buffer, ", ");
        format_argument(buffer, (bytes[index / 8] & (1u << (index % 8))) != 0);
    }
    append(buffer, static_cast<Char>(']'));
}

[[nodiscard]] constexpr u64 hash_bits(const u8 *bytes, usize size) noexcept {
    u64 result = fnv1a_hash(static_cast<u64>(size));
    if (size == 0) return result;
    const usize last_byte = bit_byte_count(size) - 1;
    for (usize index = 0; index < last_byte; index += 1) {
        result = fnv1a_hash(bytes[index], result);
    }
    return fnv1a_hash(static_cast<u64>(bytes[last_byte] & bit_last_mask(size)), result);
}

} // namespace detail

constexpr void init(Dynamic_Bit_Set *set, usize size = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(set != nullptr);

    const usize bytes = detail::bit_byte_count(size);
    init(&set->bytes, bytes, allocator);
    resize(&set->bytes, bytes);
    set->size = size;
}

constexpr void destroy(Dynamic_Bit_Set *set) noexcept {
    NOSTD_ASSERT(set != nullptr);
    destroy(&set->bytes);
    set->size = 0;
}

[[nodiscard]] constexpr bool try_reserve(Dynamic_Bit_Set *set, usize capacity) noexcept {
    NOSTD_ASSERT(set != nullptr);
    return try_reserve(&set->bytes, detail::bit_byte_count(capacity));
}

constexpr void reserve(Dynamic_Bit_Set *set, usize capacity) noexcept {
    NOSTD_ASSERT(set != nullptr);
    reserve(&set->bytes, detail::bit_byte_count(capacity));
}

[[nodiscard]] constexpr bool try_shrink_to_fit(Dynamic_Bit_Set *set) noexcept {
    NOSTD_ASSERT(set != nullptr);
    return try_shrink_to_fit(&set->bytes);
}

constexpr void shrink_to_fit(Dynamic_Bit_Set *set) noexcept {
    NOSTD_ASSERT(set != nullptr);
    shrink_to_fit(&set->bytes);
}

constexpr void resize(Dynamic_Bit_Set *set, usize size) noexcept {
    NOSTD_ASSERT(set != nullptr);

    if (size > set->size && set->size % 8 != 0) {
        set->bytes[set->size / 8] &= detail::bit_last_mask(set->size);
    }
    resize(&set->bytes, detail::bit_byte_count(size));
    set->size = size;
    if (size % 8 != 0) set->bytes[size / 8] &= detail::bit_last_mask(size);
}

template <usize N>
constexpr void clear(Bit_Set<N> *set) noexcept {
    NOSTD_ASSERT(set != nullptr);
    for (usize index = 0; index < Bit_Set<N>::BYTE_COUNT; index += 1) {
        set->bytes[index] = 0;
    }
}

constexpr void clear(Dynamic_Bit_Set *set) noexcept {
    NOSTD_ASSERT(set != nullptr);
    clear(&set->bytes);
    set->size = 0;
}

constexpr void reset(Dynamic_Bit_Set *set) noexcept {
    NOSTD_ASSERT(set != nullptr);
    fill(&set->bytes, u8{0});
}

template <usize N>
constexpr void fill(Bit_Set<N> *set, bool value) noexcept {
    NOSTD_ASSERT(set != nullptr);
    fill(set->bytes, static_cast<u8>(value ? 0xFF : 0), Bit_Set<N>::BYTE_COUNT);
    set->bytes[Bit_Set<N>::BYTE_COUNT - 1] &= Bit_Set<N>::LAST_BYTE_MASK;
}

constexpr void fill(Dynamic_Bit_Set *set, bool value) noexcept {
    NOSTD_ASSERT(set != nullptr);
    fill(&set->bytes, static_cast<u8>(value ? 0xFF : 0));
    if (set->size % 8 != 0 && set->size > 0) {
        set->bytes[set->bytes.size - 1] &= detail::bit_last_mask(set->size);
    }
}

template <usize N>
constexpr void set_bit(Bit_Set<N> *set, usize index, bool value = true) noexcept {
    NOSTD_ASSERT(set != nullptr);

    if (!detail::check_bit_index(index, N)) return;
    const usize byte_index = index / 8;
    const u32 mask         = 1u << (index % 8);
    set->bytes[byte_index] = static_cast<u8>((set->bytes[byte_index] & ~mask) | (value ? mask : 0u));
}

constexpr void set_bit(Dynamic_Bit_Set *set, usize index, bool value = true) noexcept {
    NOSTD_ASSERT(set != nullptr);

    if (!detail::check_bit_index(index, set->size)) return;
    const usize byte_index = index / 8;
    const u32 mask         = 1u << (index % 8);
    set->bytes[byte_index] = static_cast<u8>((set->bytes[byte_index] & ~mask) | (value ? mask : 0u));
}

constexpr void append(Dynamic_Bit_Set *set, bool value) noexcept {
    NOSTD_ASSERT(set != nullptr);

    const usize index = set->size;
    resize(set, checked_add(index, usize{1}));
    set_bit(set, index, value);
}

constexpr void append(Dynamic_Bit_Set *set, Slice<const bool> values) noexcept {
    NOSTD_ASSERT(set != nullptr);

    const usize start = set->size;
    resize(set, checked_add(start, values.size));
    for (usize index = 0; index < values.size; index += 1) {
        set_bit(set, start + index, values[index]);
    }
}

// A C array would otherwise decay to a pointer and convert to a single true bit.
template <usize N>
constexpr void append(Dynamic_Bit_Set *set, const bool (&values)[N]) noexcept {
    NOSTD_ASSERT(set != nullptr);
    append(set, Slice<const bool>{values});
}

constexpr bool try_append(Dynamic_Bit_Set *set, bool value) noexcept {
    NOSTD_ASSERT(set != nullptr);

    const usize capacity = detail::bit_capacity(set->bytes.capacity);
    if (set->size >= capacity) [[unlikely]] {
        return false;
    }
    resize(set, set->size + 1);
    set_bit(set, set->size - 1, value);
    return true;
}

constexpr bool try_append(Dynamic_Bit_Set *set, Slice<const bool> values) noexcept {
    NOSTD_ASSERT(set != nullptr);

    if (values.size > detail::bit_capacity(set->bytes.capacity) - set->size) return false;
    append(set, values);
    return true;
}

template <usize N>
constexpr bool try_append(Dynamic_Bit_Set *set, const bool (&values)[N]) noexcept {
    NOSTD_ASSERT(set != nullptr);
    return try_append(set, Slice<const bool>{values});
}

constexpr bool try_remove(Dynamic_Bit_Set *set, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(set != nullptr);

    if (index > set->size || count > set->size - index) [[unlikely]] {
        return false;
    }
    if (count == 0) return true;
    for (usize current = index; current < set->size - count; current += 1) {
        set_bit(set, current, (*set)[current + count]);
    }
    resize(set, set->size - count);
    return true;
}

constexpr void remove(Dynamic_Bit_Set *set, usize index, usize count = 1) noexcept {
    NOSTD_ASSERT(set != nullptr);
    if (!try_remove(set, index, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Bit_Set range (index: %, count: %) is out of bounds (size: %)!", index, count, set->size);
        NOSTD_PANIC("Bit_Set range is out of bounds!");
    }
}

template <usize N>
[[nodiscard]] constexpr bool Bit_Set<N>::operator[](usize index) const noexcept {
    if (!detail::check_bit_index(index, N)) return false;
    return (bytes[index / 8] & (1u << (index % 8))) != 0;
}

[[nodiscard]] constexpr bool Dynamic_Bit_Set::operator[](usize index) const noexcept {
    if (!detail::check_bit_index(index, size)) return false;
    return (bytes[index / 8] & (1u << (index % 8))) != 0;
}

template <usize N, usize M>
[[nodiscard]] constexpr bool operator==(const Bit_Set<N> &left, const Bit_Set<M> &right) noexcept {
    return N == M && detail::are_bit_sets_equal(left.bytes, right.bytes, N);
}

[[nodiscard]] constexpr bool operator==(const Dynamic_Bit_Set &left, const Dynamic_Bit_Set &right) noexcept {
    return left.size == right.size && detail::are_bit_sets_equal(left.bytes.data, right.bytes.data, left.size);
}

template <usize N>
[[nodiscard]] constexpr bool operator==(const Bit_Set<N> &left, const Dynamic_Bit_Set &right) noexcept {
    return N == right.size && detail::are_bit_sets_equal(left.bytes, right.bytes.data, N);
}

template <usize N>
[[nodiscard]] constexpr bool operator==(const Dynamic_Bit_Set &left, const Bit_Set<N> &right) noexcept {
    return left.size == N && detail::are_bit_sets_equal(left.bytes.data, right.bytes, N);
}

template <usize N>
constexpr auto operator++(Bit_Iterator<N> &iterator) noexcept -> Bit_Iterator<N> & {
    NOSTD_ASSERT(iterator.index < N);
    iterator.index += 1;
    return iterator;
}

constexpr auto operator++(Dynamic_Bit_Iterator &iterator) noexcept -> Dynamic_Bit_Iterator & {
    NOSTD_ASSERT(iterator.set != nullptr && iterator.index < iterator.set->size);
    iterator.index += 1;
    return iterator;
}

template <usize N>
constexpr auto operator--(Bit_Iterator<N> &iterator) noexcept -> Bit_Iterator<N> & {
    NOSTD_ASSERT(iterator.index != 0);
    iterator.index -= 1;
    return iterator;
}

constexpr auto operator--(Dynamic_Bit_Iterator &iterator) noexcept -> Dynamic_Bit_Iterator & {
    NOSTD_ASSERT(iterator.set != nullptr && iterator.index != 0);
    iterator.index -= 1;
    return iterator;
}

template <usize N>
constexpr auto operator++(Bit_Iterator<N> &iterator, int) noexcept -> Bit_Iterator<N> {
    auto previous = iterator;
    ++iterator;
    return previous;
}

constexpr auto operator++(Dynamic_Bit_Iterator &iterator, int) noexcept -> Dynamic_Bit_Iterator {
    auto previous = iterator;
    ++iterator;
    return previous;
}

template <usize N>
constexpr auto operator--(Bit_Iterator<N> &iterator, int) noexcept -> Bit_Iterator<N> {
    auto previous = iterator;
    --iterator;
    return previous;
}

constexpr auto operator--(Dynamic_Bit_Iterator &iterator, int) noexcept -> Dynamic_Bit_Iterator {
    auto previous = iterator;
    --iterator;
    return previous;
}

template <usize N>
constexpr auto operator+=(
        Bit_Iterator<N> &iterator,
        ssize offset) noexcept -> Bit_Iterator<N> & {
    if (offset >= 0) {
        const auto steps = static_cast<usize>(offset);
        NOSTD_ASSERT(steps <= N - iterator.index);
        iterator.index += steps;
    } else {
        const usize steps = static_cast<usize>(-(offset + 1)) + 1;
        NOSTD_ASSERT(steps <= iterator.index);
        iterator.index -= steps;
    }
    return iterator;
}

constexpr auto operator+=(
        Dynamic_Bit_Iterator &iterator,
        ssize offset) noexcept -> Dynamic_Bit_Iterator & {
    if (offset == 0) return iterator;
    NOSTD_ASSERT(iterator.set != nullptr);

    if (offset >= 0) {
        const auto steps = static_cast<usize>(offset);
        NOSTD_ASSERT(steps <= iterator.set->size - iterator.index);
        iterator.index += steps;
    } else {
        const usize steps = static_cast<usize>(-(offset + 1)) + 1;
        NOSTD_ASSERT(steps <= iterator.index);
        iterator.index -= steps;
    }
    return iterator;
}

template <usize N>
constexpr auto operator-=(
        Bit_Iterator<N> &iterator,
        ssize offset) noexcept -> Bit_Iterator<N> & {
    if (offset >= 0) {
        const auto steps = static_cast<usize>(offset);
        NOSTD_ASSERT(steps <= iterator.index);
        iterator.index -= steps;
    } else {
        const usize steps = static_cast<usize>(-(offset + 1)) + 1;
        NOSTD_ASSERT(steps <= N - iterator.index);
        iterator.index += steps;
    }
    return iterator;
}

constexpr auto operator-=(
        Dynamic_Bit_Iterator &iterator,
        ssize offset) noexcept -> Dynamic_Bit_Iterator & {
    if (offset == 0) return iterator;
    NOSTD_ASSERT(iterator.set != nullptr);

    if (offset >= 0) {
        const auto steps = static_cast<usize>(offset);
        NOSTD_ASSERT(steps <= iterator.index);
        iterator.index -= steps;
    } else {
        const usize steps = static_cast<usize>(-(offset + 1)) + 1;
        NOSTD_ASSERT(steps <= iterator.set->size - iterator.index);
        iterator.index += steps;
    }
    return iterator;
}

template <usize N>
[[nodiscard]] constexpr auto operator+(
        Bit_Iterator<N> iterator,
        ssize offset) noexcept -> Bit_Iterator<N> {
    iterator += offset;
    return iterator;
}

[[nodiscard]] constexpr auto operator+(
        Dynamic_Bit_Iterator iterator,
        ssize offset) noexcept -> Dynamic_Bit_Iterator {
    iterator += offset;
    return iterator;
}

template <usize N>
[[nodiscard]] constexpr auto operator-(
        Bit_Iterator<N> iterator,
        ssize offset) noexcept -> Bit_Iterator<N> {
    iterator -= offset;
    return iterator;
}

[[nodiscard]] constexpr auto operator-(
        Dynamic_Bit_Iterator iterator,
        ssize offset) noexcept -> Dynamic_Bit_Iterator {
    iterator -= offset;
    return iterator;
}

template <usize N>
[[nodiscard]] constexpr bool operator*(const Bit_Iterator<N> &iterator) noexcept {
    NOSTD_ASSERT(iterator.set != nullptr);
    return (*iterator.set)[iterator.index];
}

[[nodiscard]] constexpr bool operator*(const Dynamic_Bit_Iterator &iterator) noexcept {
    NOSTD_ASSERT(iterator.set != nullptr);
    return (*iterator.set)[iterator.index];
}

template <usize N>
[[nodiscard]] constexpr bool operator==(const Bit_Iterator<N> &left, const Bit_Iterator<N> &right) noexcept {
    return left.set == right.set && left.index == right.index;
}

[[nodiscard]] constexpr bool operator==(const Dynamic_Bit_Iterator &left, const Dynamic_Bit_Iterator &right) noexcept {
    return left.set == right.set && left.index == right.index;
}

// Bits are values, so the extrema return bool.
template <usize N>
[[nodiscard]] constexpr bool min(const Bit_Set<N> &set) noexcept {
    return !detail::contains_bit(set.bytes, N, false);
}

[[nodiscard]] constexpr bool min(const Dynamic_Bit_Set &set) noexcept {
    if (set.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "min() expects a non-empty range (size: %)!", set.size);
        NOSTD_PANIC("min() expects a non-empty range!");
    }
    return !detail::contains_bit(set.bytes.data, set.size, false);
}

template <usize N>
[[nodiscard]] constexpr bool max(const Bit_Set<N> &set) noexcept {
    return detail::contains_bit(set.bytes, N, true);
}

[[nodiscard]] constexpr bool max(const Dynamic_Bit_Set &set) noexcept {
    if (set.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "max() expects a non-empty range (size: %)!", set.size);
        NOSTD_PANIC("max() expects a non-empty range!");
    }
    return detail::contains_bit(set.bytes.data, set.size, true);
}

template <usize N>
[[nodiscard]] constexpr bool is_empty(const Bit_Set<N> &) noexcept {
    return false;
}

[[nodiscard]] constexpr bool is_empty(const Dynamic_Bit_Set &set) noexcept {
    return set.size == 0;
}

template <usize N>
[[nodiscard]] constexpr bool contains(const Bit_Set<N> &set, bool value) noexcept {
    return detail::contains_bit(set.bytes, N, value);
}

[[nodiscard]] constexpr bool contains(const Dynamic_Bit_Set &set, bool value) noexcept {
    return detail::contains_bit(set.bytes.data, set.size, value);
}

template <usize N>
[[nodiscard]] constexpr usize count_set_bits(const Bit_Set<N> &set) noexcept {
    return detail::count_set_bits(set.bytes, N);
}

[[nodiscard]] constexpr usize count_set_bits(const Dynamic_Bit_Set &set) noexcept {
    return detail::count_set_bits(set.bytes.data, set.size);
}

template <usize N>
[[nodiscard]] constexpr usize count(const Bit_Set<N> &set, bool value) noexcept {
    const usize ones = count_set_bits(set);
    return value ? ones : N - ones;
}

[[nodiscard]] constexpr usize count(const Dynamic_Bit_Set &set, bool value) noexcept {
    const usize ones = count_set_bits(set);
    return value ? ones : set.size - ones;
}

[[nodiscard]] constexpr usize get_capacity(const Dynamic_Bit_Set &set) noexcept {
    return detail::bit_capacity(set.bytes.capacity);
}

template <usize N>
[[nodiscard]] constexpr auto begin(const Bit_Set<N> &set) noexcept -> Bit_Iterator<N> {
    return {
        .set = &set,
        .index = 0
    };
}

template <usize N>
[[nodiscard]] constexpr auto end(const Bit_Set<N> &set) noexcept -> Bit_Iterator<N> {
    return {
        .set = &set,
        .index = N
    };
}

[[nodiscard]] constexpr auto begin(const Dynamic_Bit_Set &set) noexcept -> Dynamic_Bit_Iterator {
    return {
        .set = &set,
        .index = 0
    };
}

[[nodiscard]] constexpr auto end(const Dynamic_Bit_Set &set) noexcept -> Dynamic_Bit_Iterator {
    return {
        .set = &set,
        .index = set.size
    };
}

template <usize N, typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, bool>
constexpr void sort(Bit_Set<N> *set, const Less &less = {}) noexcept {
    NOSTD_ASSERT(set != nullptr);

    const bool descending = less(true, false);
    if (!descending && !less(false, true)) return;
    detail::sort_bits(set->bytes, N, descending);
}

template <typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, bool>
constexpr void sort(Dynamic_Bit_Set *set, const Less &less = {}) noexcept {
    NOSTD_ASSERT(set != nullptr);

    const bool descending = less(true, false);
    if (!descending && !less(false, true)) return;
    detail::sort_bits(set->bytes.data, set->size, descending);
}

template <usize N, typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, bool>
constexpr void stable_sort(Bit_Set<N> *set, const Less &less = {}) noexcept {
    NOSTD_ASSERT(set != nullptr);
    sort(set, less);
}

template <typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, bool>
constexpr void stable_sort(Dynamic_Bit_Set *set, const Less &less = {}) noexcept {
    NOSTD_ASSERT(set != nullptr);
    sort(set, less);
}

template <usize N, typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, bool>
[[nodiscard]] constexpr bool is_sorted(const Bit_Set<N> &set, const Less &less = {}) noexcept {
    return detail::are_bits_sorted(set.bytes, N, less);
}

template <typename Less = detail::Sort_Less_Than>
    requires Is_Less_Function<Less, bool>
[[nodiscard]] constexpr bool is_sorted(const Dynamic_Bit_Set &set, const Less &less = {}) noexcept {
    return detail::are_bits_sorted(set.bytes.data, set.size, less);
}

template <Is_Character Char, usize N>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Bit_Set<N> &set) noexcept {
    detail::format_bits(buffer, set.bytes, N);
}

template <Is_Character Char>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Dynamic_Bit_Set &set) noexcept {
    detail::format_bits(buffer, set.bytes.data, set.size);
}

template <usize N>
[[nodiscard]] constexpr u64 hash(const Bit_Set<N> &set) noexcept {
    return detail::hash_bits(set.bytes, N);
}

[[nodiscard]] constexpr u64 hash(const Dynamic_Bit_Set &set) noexcept {
    return detail::hash_bits(set.bytes.data, set.size);
}

} // namespace nostd
