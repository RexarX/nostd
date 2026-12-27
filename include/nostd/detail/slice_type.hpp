#pragma once

#include <nostd/assert.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/types.hpp>

namespace nostd {

template <typename T>
struct Slice {
    T *data    = nullptr;
    usize size = 0;

    constexpr Slice() noexcept = default;
    constexpr Slice(T *pointer, usize count) noexcept
            : data(pointer)
            , size(count) {}

    // Check conversion on the whole array to preserve its element stride.
    template <typename U, usize N>
        requires requires(U (*array)[N]) { static_cast<T (*)[N]>(array); }
    constexpr Slice(U (&array)[N]) noexcept
            : data(array)
            , size(N) {}

    [[nodiscard]] constexpr T &operator[](usize index) const noexcept;

    // Slice<T> can be passed where Slice<const T> is expected.
    template <typename U>
        requires Is_Same<Remove_Const_Type<U>, T> && Is_Const<U>
    [[nodiscard]] constexpr operator Slice<U>() const noexcept;
};

template <typename T, usize N>
Slice(T (&)[N]) -> Slice<T>;

template <typename T>
template <typename U>
    requires Is_Same<Remove_Const_Type<U>, T> && Is_Const<U>
[[nodiscard]] constexpr Slice<T>::operator Slice<U>() const noexcept {
    return {data, size};
}

template <typename T>
[[nodiscard]] constexpr T &Slice<T>::operator[](usize index) const noexcept {
    NOSTD_ASSERT(data != nullptr);
    if (index >= size) [[unlikely]] {
        NOSTD_ASSERT(false, "Slice index (%) is out of bounds (size: %)!", index, size);
        NOSTD_PANIC("Slice index is out of bounds!");
    }
    return data[index];
}

template <typename T>
[[nodiscard]] constexpr T *try_get(Slice<T> view, usize index) noexcept {
    if (index >= view.size) return nullptr;
    NOSTD_ASSERT(view.data != nullptr);
    return view.data + index;
}

template <typename T>
[[nodiscard]] constexpr auto create_slice(T *data, usize size) noexcept -> Slice<T> {
    NOSTD_ASSERT(data != nullptr || size == 0);
    return {data, size};
}

template <typename T>
constexpr void advance(Slice<T> *view, usize amount = 1) noexcept {
    NOSTD_ASSERT(view != nullptr);
    NOSTD_ASSERT(view->data != nullptr || view->size == 0);
    NOSTD_ASSERT(amount <= view->size);
    if (amount == 0) [[unlikely]] {
        return;
    }

    view->data += amount;
    view->size -= amount;
}

template <typename T>
constexpr void retract(Slice<T> *view, usize amount = 1) noexcept {
    NOSTD_ASSERT(view != nullptr);
    NOSTD_ASSERT(view->data != nullptr || view->size == 0);
    NOSTD_ASSERT(amount <= view->size, "Retract amount (%) exceeds size (%)!", amount, view->size);
    if (amount == 0) [[unlikely]] {
        return;
    }

    view->size -= amount;
}

template <typename T>
[[nodiscard]] constexpr auto slice(Slice<T> view, usize offset) noexcept -> Slice<T> {
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    NOSTD_ASSERT(offset <= view.size, "Slice offset (%) exceeds size (%)!", offset, view.size);

    Slice<T> result;
    result.size = view.size - offset;
    if (view.data != nullptr) result.data = view.data + offset;
    return result;
}

template <typename T>
[[nodiscard]] constexpr auto slice(
        Slice<T> view,
        usize offset,
        usize count) noexcept -> Slice<T> {
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    NOSTD_ASSERT(offset <= view.size, "Slice offset (%) exceeds size (%)!", offset, view.size);
    NOSTD_ASSERT(count <= view.size - offset, "Slice count (%) exceeds remaining size (%)!", count, view.size - offset);

    Slice<T> result;
    result.size = count;
    if (view.data != nullptr) result.data = view.data + offset;
    return result;
}

template <typename T>
[[nodiscard]] constexpr bool is_empty(Slice<T> view) noexcept {
    return view.data == nullptr || view.size == 0;
}

template <typename T>
[[nodiscard]] constexpr T *begin(Slice<T> view) noexcept {
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    return view.data;
}

template <typename T>
[[nodiscard]] constexpr T *end(Slice<T> view) noexcept {
    NOSTD_ASSERT(view.data != nullptr || view.size == 0);
    if (view.data == nullptr) return nullptr;
    return view.data + view.size;
}

} // namespace nostd
