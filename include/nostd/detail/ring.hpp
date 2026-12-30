#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/assert.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd::detail {

template <typename Ring>
[[nodiscard]] constexpr usize get_ring_slot(const Ring &ring, usize index) noexcept {
    const usize room = ring.capacity - ring.head;
    if (index < room) return ring.head + index;
    return index - room;
}

template <typename Ring>
[[nodiscard]] constexpr const auto &ring_at(const Ring &ring, usize index) noexcept {
    return ring.data[get_ring_slot(ring, index)];
}

template <typename Ring>
constexpr void remember_ring_allocator(Ring *ring) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    if (is_valid(ring->allocator)) [[likely]] {
        return;
    }
    if consteval {
        return;
    }
    ring->allocator = get_allocator();
    NOSTD_ASSERT(is_valid(ring->allocator));
}

// One sequence, including the wrap from the end of the buffer back to index 0.
// Matches hash_range of the same elements laid out contiguously.
template <typename Ring>
[[nodiscard]] constexpr u64 hash_ring(const Ring &ring) noexcept {
    using T = Remove_CVRef_Type<decltype(ring.data[0])>;
    if (ring.size == 0 || ring.size <= ring.capacity - ring.head) {
        const T *data = ring.size == 0 ? nullptr : ring.data + ring.head;
        return hash_range(data, ring.size);
    }

    const usize tail   = ring.capacity - ring.head;
    const usize newest = ring.size - tail;
    if constexpr (Is_Character<T> || (sizeof(T) == 1 && (Is_Integer<T> || Is_Bool<T>))) {
        u64 result = FNV_64_OFFSET_BIAS;
        result     = hash_units<Byte_Hash_Kind::FNV1A_64>(Slice{ring.data + ring.head, tail}, result);
        result     = hash_units<Byte_Hash_Kind::FNV1A_64>(Slice{ring.data, newest}, result);
        return result;
    } else {
        u64 result = knuth_hash(static_cast<u64>(ring.size));
        for (usize index = 0; index < tail; index += 1) {
            result = combine_hashes(result, hash(ring.data[ring.head + index]));
        }
        for (usize index = 0; index < newest; index += 1) {
            result = combine_hashes(result, hash(ring.data[index]));
        }
        return result;
    }
}

// The sequence occupies [0, size) afterwards. Size 0 only clears `head`.
template <typename Ring>
constexpr void move_ring_to_front(Ring *ring) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    if (ring->head == 0 || ring->size == 0) {
        ring->head = 0;
        return;
    }

    if constexpr (Is_Pointer<decltype(ring->data)>) {
        NOSTD_ASSERT(ring->data != nullptr);
    }
    NOSTD_ASSERT(ring->head < ring->capacity);
    if (ring->size <= ring->capacity - ring->head) {
        move(ring->data, ring->data + ring->head, ring->size);
    } else {
        reverse(ring->data, ring->head);
        reverse(ring->data + ring->head, ring->capacity - ring->head);
        reverse(ring->data, ring->capacity);
    }
    ring->head = 0;
}

template <typename Ring>
constexpr void destroy_ring(Ring *ring) noexcept {
    NOSTD_ASSERT(ring != nullptr);

    if (ring->data != nullptr) {
        if !consteval {
            NOSTD_ASSERT(is_valid(ring->allocator));
        }
        any_free_array(ring->allocator, ring->data);
    }
    ring->data      = nullptr;
    ring->size      = 0;
    ring->capacity  = 0;
    ring->head      = 0;
    ring->allocator = {};
}

template <typename Ring>
[[nodiscard]] constexpr bool try_shrink_to_fit_ring(Ring *ring) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    NOSTD_ASSERT(ring->size <= ring->capacity);

    if (ring->size == 0) ring->head = 0;
    if (ring->capacity == ring->size) return true;

    remember_ring_allocator(ring);
    if (ring->size == 0) {
        any_free_array(ring->allocator, ring->data);
        ring->data     = nullptr;
        ring->capacity = 0;
        return true;
    }

    move_ring_to_front(ring);
    auto *memory = any_resize_array(ring->allocator, ring->data, ring->capacity, ring->size);
    if (memory == nullptr) [[unlikely]] {
        return false;
    }

    ring->data     = memory;
    ring->capacity = ring->size;
    return true;
}

template <typename Ring>
[[nodiscard]] constexpr usize get_checked_ring_slot(const Ring &ring, usize index) noexcept {
    if (index >= ring.size) [[unlikely]] {
        NOSTD_ASSERT(false, "Ring index (%) is out of bounds (size: %)!", index, ring.size);
        NOSTD_PANIC("Ring index is out of bounds!");
    }
    return get_ring_slot(ring, index);
}

template <bool First, typename Ring, Is_Trivial_Value T>
constexpr void push_ring_unchecked(Ring *ring, const T &value) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    NOSTD_ASSERT(ring->size < ring->capacity);
    if constexpr (First) {
        if (ring->head == 0) ring->head = ring->capacity - 1;
        else ring->head -= 1;
        ring->data[ring->head] = value;
    } else {
        ring->data[get_ring_slot(*ring, ring->size)] = value;
    }
    ring->size += 1;
}

template <bool First, typename Ring, Is_Trivial_Value T>
constexpr bool try_push_ring(Ring *ring, const T &value) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    if (ring->size >= ring->capacity) return false;
    push_ring_unchecked<First>(ring, value);
    return true;
}

template <bool First, usize N, typename Ring, Is_Trivial_Value T>
constexpr void push_ring(Ring *ring, const T &value, usize minimum) noexcept {
    if (try_push_ring<First>(ring, value)) [[likely]] {
        return;
    }
    if constexpr (N == 0) {
        usize required = 0;
        if (!try_add(&required, ring->size, usize{1})) [[unlikely]] {
            NOSTD_ASSERT(false, "Ring size overflow: size (%) + 1!", ring->size);
            NOSTD_PANIC("Ring size overflow!");
        }
        // Growing can invalidate a reference into this ring.
        const T saved = value;
        reserve(ring, grow_capacity(ring->capacity, required, minimum));
        push_ring_unchecked<First>(ring, saved);
    } else {
        NOSTD_ASSERT(false, "Ring is already full (size: %)!", N);
        NOSTD_PANIC("Ring is already full!");
    }
}

template <bool First, typename Ring, Is_Trivial_Value T>
constexpr bool try_push_ring_slice(Ring *ring, Slice<const T> values) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    NOSTD_ASSERT(values.data != nullptr || values.size == 0);
    if (values.size > ring->capacity - ring->size) return false;
    if (values.size == 0) return true;

    usize start = get_ring_slot(*ring, ring->size);
    if constexpr (First) {
        if (values.size <= ring->head) ring->head -= values.size;
        else ring->head = ring->capacity - (values.size - ring->head);
        start = ring->head;
    }

    const usize room = ring->capacity - start;
    const usize tail = values.size < room ? values.size : room;
    move(ring->data + start, values.data, tail);
    if (tail < values.size) move(ring->data, values.data + tail, values.size - tail);
    ring->size += values.size;
    return true;
}

template <bool First, usize N, typename Ring, Is_Trivial_Value T>
constexpr void push_ring_slice(Ring *ring, Slice<const T> values, usize minimum) noexcept {
    if (try_push_ring_slice<First>(ring, values)) return;
    if constexpr (N == 0) {
        const usize required = checked_add(ring->size, values.size);
        const usize capacity = grow_capacity(ring->capacity, required, minimum);
        if (elements_overlap(ring->data, ring->capacity, values.data, values.size)) {
            // A physical slice can straddle the head. Keep the old buffer until both copies finish.
            Ring grown;
            init(&grown, capacity, ring->allocator);
            T *existing = grown.data + (First ? values.size : 0);
            T *added    = grown.data + (First ? 0 : ring->size);
            const usize room = ring->capacity - ring->head;
            const usize tail = ring->size < room ? ring->size : room;
            copy(existing, ring->data + ring->head, tail);
            copy(existing + tail, ring->data, ring->size - tail);
            copy(added, values.data, values.size);
            grown.size = required;
            destroy_ring(ring);
            *ring = grown;
            return;
        }
        reserve(ring, capacity);
        if (try_push_ring_slice<First>(ring, values)) return;
    }
    NOSTD_ASSERT(false, "Cannot push % elements into ring (size: %, capacity: %)!", values.size, ring->size, ring->capacity);
    NOSTD_PANIC("Not enough capacity to push elements into ring!");
}

template <bool First, typename Ring>
constexpr bool try_pop_ring(Ring *ring, usize count) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    if (count > ring->size) return false;

    ring->size -= count;
    if (ring->size == 0) ring->head = 0;
    else if constexpr (First) ring->head = get_ring_slot(*ring, count);
    return true;
}

template <typename Ring>
constexpr auto pop_ring_first(Ring *ring) noexcept {
    NOSTD_ASSERT(ring != nullptr);
    if (ring->size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Ring is empty!");
        NOSTD_PANIC("Ring is empty!");
    }

    const auto value = ring->data[ring->head];
    ring->size -= 1;
    ring->head += 1;
    if (ring->size == 0 || ring->head == ring->capacity) ring->head = 0;
    return value;
}

} // namespace nostd::detail
