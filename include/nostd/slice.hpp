#pragma once

#include <nostd/detail/slice_type.hpp>

#include <nostd/assert.hpp>
#include <nostd/algorithm.hpp>
#include <nostd/hash.hpp>
#include <nostd/sort.hpp>
#include <nostd/checked.hpp>
#include <nostd/panic.hpp>
#include <nostd/meta.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>

namespace nostd {

namespace detail {

template <typename T>
struct Slice_Tag {
    static constexpr bool value = false;
};

template <typename T>
struct Slice_Tag<Slice<T>> {
    static constexpr bool value = true;
};

template <typename T>
concept Is_Slice = Slice_Tag<T>::value;

} // namespace detail

template <typename T, typename U>
    requires (!detail::Is_Slice<U>)
[[nodiscard]] constexpr Find_Index find_index(Slice<T> view, const U &needle) noexcept {
    return find_index(view.data, view.size, needle);
}

template <typename T, typename U>
[[nodiscard]] constexpr Find_Index find_index(Slice<T> view, Slice<U> needle) noexcept {
    return find_index(view.data, view.size, needle.data, needle.size, 0);
}

template <typename T, typename U>
[[nodiscard]] constexpr s32 compare(Slice<T> left, Slice<U> right) noexcept {
    return compare(left.data, left.size, right.data, right.size);
}

template <typename T>
[[nodiscard]] constexpr const T &min(Slice<T> view) noexcept {
    return min(view.data, view.size);
}

template <typename T>
[[nodiscard]] constexpr const T &max(Slice<T> view) noexcept {
    return max(view.data, view.size);
}

template <typename T, typename U>
    requires (!detail::Is_Slice<U>)
[[nodiscard]] constexpr usize count(Slice<T> view, const U &value) noexcept {
    return count(view.data, view.size, value);
}

template <typename Dst, typename Src>
    requires Is_Trivial_Value<Dst>
constexpr void copy(Slice<Dst> destination, Slice<Src> source) noexcept {
    using Src_Value = Remove_Const_Type<Src>;
    static_assert(Is_Same<Dst, Src_Value>, "copy() expects the source and destination element types to match!");
    NOSTD_ASSERT(destination.data != nullptr || destination.size == 0);
    NOSTD_ASSERT(source.data != nullptr || source.size == 0);
    NOSTD_ASSERT(destination.size >= source.size, "Destanation size (%) is smaller than source size (%)!", destination.size, source.size);
    if (source.size == 0) [[unlikely]] {
        return;
    }
    copy(destination.data, source.data, source.size);
}

template <Is_Trivial_Value T>
constexpr void fill(Slice<T> destination, const T &value) noexcept {
    NOSTD_ASSERT(destination.data != nullptr || destination.size == 0);
    if (destination.size == 0) [[unlikely]] {
        return;
    }
    fill(destination.data, value, destination.size);
}

template <Is_Trivially_Copyable T>
    requires Is_Const<T>
[[nodiscard]] inline auto as_bytes(Slice<T> view) noexcept -> Slice<const u8> {
    using Value = Remove_Const_Type<T>;
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    usize byte_count = 0;
    if (!try_multiply(&byte_count, view.size, sizeof(Value))) [[unlikely]] {
        NOSTD_ASSERT(false, "Slice size (%) is too large to convert to bytes!", view.size);
        NOSTD_PANIC("Slice size is too large to convert to bytes!");
    }

    Slice<const u8> bytes;
    bytes.data = reinterpret_cast<const u8 *>(view.data);
    bytes.size = byte_count;
    return bytes;
}

template <Is_Trivially_Copyable T>
    requires (!Is_Const<T>)
[[nodiscard]] inline auto as_bytes(Slice<T> view) noexcept -> Slice<u8> {
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    usize byte_count = 0;
    if (!try_multiply(&byte_count, view.size, sizeof(T))) [[unlikely]] {
        NOSTD_ASSERT(false, "Slice size (%) is too large to convert to bytes!", view.size);
        NOSTD_PANIC("Slice size is too large to convert to bytes!");
    }

    Slice<u8> bytes;
    bytes.data = reinterpret_cast<u8 *>(view.data);
    bytes.size = byte_count;
    return bytes;
}

template <typename T, typename U>
[[nodiscard]] constexpr bool operator==(Slice<T> left, Slice<U> right) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "operator==() expects the element types to support ==!");
    return ranges_equal(left.data, left.size, right.data, right.size);
}

template <typename T, typename U>
[[nodiscard]] constexpr bool operator!=(Slice<T> left, Slice<U> right) noexcept {
    return !(left == right);
}

template <typename T, typename U>
    requires (!detail::Is_Slice<U>)
[[nodiscard]] constexpr bool begins_with(Slice<T> view, const U &prefix) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "begins_with() expects the element type to support ==!");
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    return view.size > 0 && Default_Equal{}(view.data[0], prefix);
}

template <typename T, typename U>
[[nodiscard]] constexpr bool begins_with(Slice<T> view, Slice<U> prefix) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "begins_with() expects the element types to support ==!");
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    NOSTD_ASSERT(prefix.data != nullptr || prefix.size == 0);
    if (prefix.size > view.size) return false;

    for (usize index = 0; index < prefix.size; index += 1) {
        if (!Default_Equal{}(view.data[index], prefix.data[index])) return false;
    }
    return true;
}

template <typename T, typename U>
    requires (!detail::Is_Slice<U>)
[[nodiscard]] constexpr bool ends_with(Slice<T> view, const U &suffix) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "ends_with() expects the element type to support ==!");
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    return view.size > 0 && Default_Equal{}(view.data[view.size - 1], suffix);
}

template <typename T, typename U>
[[nodiscard]] constexpr bool ends_with(Slice<T> view, Slice<U> suffix) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "ends_with() expects the element types to support ==!");
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    NOSTD_ASSERT(suffix.data != nullptr || suffix.size == 0);
    if (suffix.size > view.size) return false;

    const usize start = view.size - suffix.size;
    for (usize index = 0; index < suffix.size; index += 1) {
        if (!Default_Equal{}(view.data[start + index], suffix.data[index])) return false;
    }
    return true;
}

template <typename T, typename U>
    requires (!detail::Is_Slice<U>)
[[nodiscard]] constexpr bool contains(Slice<T> view, const U &needle) noexcept {
    return contains(view.data, view.size, needle);
}

template <typename T, typename U>
[[nodiscard]] constexpr bool contains(Slice<T> view, Slice<U> needle) noexcept {
    return contains(view.data, view.size, needle.data, needle.size);
}

template <Is_Character Char, typename T>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, Slice<T> value) noexcept {
    format_array(buffer, value.data, value.size);
}

template <Is_Trivial_Value T>
constexpr void sort(Slice<T> view, Allocator allocator = get_allocator()) noexcept {
    sort(view.data, view.size, allocator);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Slice<T> view, const Less &less, Allocator allocator = get_allocator()) noexcept {
    sort(view.data, view.size, less, allocator);
}

template <Is_Trivial_Value T>
constexpr void stable_sort(Slice<T> view, Allocator allocator = get_allocator()) noexcept {
    stable_sort(view.data, view.size, allocator);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Slice<T> view, const Less &less, Allocator allocator = get_allocator()) noexcept {
    stable_sort(view.data, view.size, less, allocator);
}

template <typename T>
[[nodiscard]] constexpr bool is_sorted(Slice<T> view) noexcept {
    return is_sorted(view.data, view.size);
}

template <typename T, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(Slice<T> view, const Less &less) noexcept {
    return is_sorted(view.data, view.size, less);
}

// Hashes the elements in order.
template <typename T>
[[nodiscard]] constexpr u64 hash(Slice<T> view) noexcept {
    return hash_range(view);
}

} // namespace nostd
