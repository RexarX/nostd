#pragma once

#include <nostd/assert.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/types.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

// Jai flips the sign bit so all-zero storage means null and displacement zero
// can address the base itself. Move the whole region, including the target.
template <typename T, Is_Signed_Integer Offset = s32>
struct Relative_Pointer {
    Offset value = 0;
};

// Leave the old value intact if the displacement cannot be represented.
template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] inline bool encode(
        Relative_Pointer<T, Offset> *pointer,
        Identity<T *> target,
        const void *base = nullptr) noexcept {
    NOSTD_ASSERT(pointer != nullptr);
    if (target == nullptr) {
        pointer->value = 0;
        return true;
    }

    const uptr origin   = reinterpret_cast<uptr>(base != nullptr ? base : pointer);
    const uptr address  = reinterpret_cast<uptr>(target);
    const uptr distance = address < origin ? origin - address : address - origin;
    if (distance > static_cast<u64>(detail::signed_integer_max<Offset>())) return false;
    const auto offset = static_cast<Offset>(distance);
    pointer->value = static_cast<Offset>((address < origin ? -offset : offset) ^ detail::signed_integer_min<Offset>());
    return true;
}

template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] constexpr bool is_null(Relative_Pointer<T, Offset> pointer) noexcept {
    return pointer.value == 0;
}

template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] constexpr Offset get_offset(Relative_Pointer<T, Offset> pointer) noexcept {
    if (is_null(pointer)) return 0;
    return static_cast<Offset>(pointer.value ^ detail::signed_integer_min<Offset>());
}

// The caller owns the target and its lifetime. Use the bounded overload for mapped data.
template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] inline T *decode(const Relative_Pointer<T, Offset> *pointer, const void *base = nullptr) noexcept {
    NOSTD_ASSERT(pointer != nullptr);
    if (is_null(*pointer)) return nullptr;

    const uptr origin  = reinterpret_cast<uptr>(base != nullptr ? base : pointer);
    const Offset delta = get_offset(*pointer);
    if (delta < 0) {
        if (static_cast<u64>(-delta) > origin) return nullptr;
    } else if (static_cast<u64>(delta) > USIZE_MAX - origin) {
        return nullptr;
    }
    const uptr address = origin + static_cast<uptr>(delta);
    if (address % alignof(T) != 0) return nullptr;
    return reinterpret_cast<T *>(address);
}

template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] inline const T *decode(
        const Relative_Pointer<T, Offset> *pointer,
        Slice<const u8> region,
        const void *base = nullptr) noexcept {
    const T *target = decode(pointer, base);
    if (target == nullptr || region.data == nullptr || region.size < sizeof(T)) return nullptr;
    const uptr start   = reinterpret_cast<uptr>(region.data);
    const uptr address = reinterpret_cast<uptr>(target);
    if (address < start || address - start > region.size - sizeof(T)) return nullptr;
    return target;
}

// Compare, hash and print the stored displacement independently of the mapping address.
template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] constexpr bool operator==(Relative_Pointer<T, Offset> left, Relative_Pointer<T, Offset> right) noexcept {
    return left.value == right.value;
}

template <Is_Character Char, typename T, Is_Signed_Integer Offset>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, Relative_Pointer<T, Offset> pointer) noexcept {
    NOSTD_ASSERT(buffer != nullptr);
    if (is_null(pointer)) append_ascii(buffer, "null");
    else                  format_argument(buffer, static_cast<s64>(get_offset(pointer)));
}

template <typename T, Is_Signed_Integer Offset>
[[nodiscard]] constexpr u64 hash(Relative_Pointer<T, Offset> pointer) noexcept {
    return hash(pointer.value);
}

} // namespace nostd
