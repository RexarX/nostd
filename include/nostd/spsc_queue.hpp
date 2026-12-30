#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/assert.hpp>
#include <nostd/atomic.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/platform.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/queue.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

namespace detail {

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4324) // Intentional cache-line padding.
#endif

// Positions wrap at twice the capacity, so full and empty are distinct even at N = 1.
struct SPSC_Ring {
    mutable usize read              = 0;
    usize cached_write              = 0;
    // Keep producer and consumer writes on separate cache lines.
    alignas(64) mutable usize write = 0;
    usize cached_read               = 0;
};

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif

struct SPSC_Block {
    SPSC_Ring ring;
    usize capacity   = 0;
    SPSC_Block *next = nullptr;
    void *data       = nullptr;
};

[[nodiscard]] NOSTD_API SPSC_Block *create_spsc_block(
        Allocator allocator,
        usize capacity,
        usize size,
        usize alignment) noexcept;

NOSTD_API void destroy_spsc_blocks(Allocator allocator, SPSC_Block *block) noexcept;

[[nodiscard]] constexpr usize spsc_distance(usize read, usize write, usize capacity) noexcept {
    return write >= read ? write - read : capacity * 2 - read + write;
}

[[nodiscard]] inline usize get_spsc_ring_size(const SPSC_Ring &ring, usize capacity) noexcept {
    const usize read  = atomic_load(&ring.read, Memory_Order::RELAXED);
    const usize write = atomic_load(&ring.write, Memory_Order::RELAXED);
    const usize count = spsc_distance(read, write, capacity);
    // Independent loads can observe positions from different turns around the ring.
    return count <= capacity ? count : capacity;
}

[[nodiscard]] constexpr usize advance_spsc(usize position, usize count, usize capacity) noexcept {
    const usize left = capacity * 2 - position;
    return count < left ? position + count : count - left;
}

template <bool Require_All, Is_Trivial_Value T>
[[nodiscard]] inline usize write_spsc(
        SPSC_Ring *ring,
        Slice<T> storage,
        Slice<const Identity<T>> items) noexcept {
    const usize capacity = storage.size;
    usize count          = items.size;
    const usize write    = atomic_load(&ring->write, Memory_Order::RELAXED);
    if (count > capacity - spsc_distance(ring->cached_read, write, capacity)) {
        ring->cached_read = atomic_load(&ring->read, Memory_Order::ACQUIRE);
        const usize room  = capacity - spsc_distance(ring->cached_read, write, capacity);
        if (count > room) {
            if constexpr (Require_All) {
                return 0;
            } else {
                if (room == 0) return 0;
                count = room;
            }
        }
    }
    const usize index = write < capacity ? write : write - capacity;
    const usize first = count < capacity - index ? count : capacity - index;
    copy(storage.data + index, items.data, first);
    if (count > first) copy(storage.data, items.data + first, count - first);
    atomic_store(&ring->write, advance_spsc(write, count, capacity), Memory_Order::RELEASE);
    return count;
}

template <Is_Trivial_Value T>
[[nodiscard]] inline usize read_spsc(
        SPSC_Ring *ring,
        Slice<const Identity<T>> storage,
        T *output,
        usize count) noexcept {
    const usize capacity = storage.size;
    const usize read     = atomic_load(&ring->read, Memory_Order::RELAXED);
    if (count > spsc_distance(read, ring->cached_write, capacity)) {
        ring->cached_write    = atomic_load(&ring->write, Memory_Order::ACQUIRE);
        const usize available = spsc_distance(read, ring->cached_write, capacity);
        if (available == 0) return 0;
        if (count > available) count = available;
    }

    if (output != nullptr) {
        const usize index = read < capacity ? read : read - capacity;
        const usize first = count < capacity - index ? count : capacity - index;
        copy(output, storage.data + index, first);
        if (count > first) copy(output + first, storage.data, count - first);
    }
    atomic_store(&ring->read, advance_spsc(read, count, capacity), Memory_Order::RELEASE);
    return count;
}

} // namespace detail

// One producer and one consumer. N > 0 stores exactly N elements inline.
// Initialize, format and destroy only while idle. Do not copy a live queue.
template <Is_Trivial_Value T, usize N = 0>
struct SPSC_Queue {
    static_assert(N <= USIZE_MAX / 2, "SPSC queue capacity is too large!");

    detail::SPSC_Ring _ring;
    T data[N] = {};
};

// Only the producer allocates. Growth inherits the allocator's progress guarantees.
// Retain the geometrically growing rings until destroy.
template <Is_Trivial_Value T>
struct SPSC_Queue<T, 0> {
    mutable detail::SPSC_Block *_first = nullptr;
    detail::SPSC_Block *_head          = nullptr;
    detail::SPSC_Block *_tail          = nullptr;
    Allocator allocator;
};

template <Is_Trivial_Value T>
inline void init(SPSC_Queue<T> *queue, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(queue->_first == nullptr);
    NOSTD_ASSERT(is_valid(allocator));

    queue->allocator = allocator;
    if (capacity != 0) {
        queue->_first = detail::create_spsc_block(allocator, capacity, sizeof(T), alignof(T));
        queue->_tail  = queue->_first;
    }
}

template <Is_Trivial_Value T, usize N>
inline void destroy(SPSC_Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);

    if constexpr (N == 0) {
        detail::destroy_spsc_blocks(queue->allocator, queue->_first);
        *queue = {};
    } else {
        queue->_ring = {};
    }
}

// Returns the number accepted. Only a fixed queue can return a short count.
template <Is_Trivial_Value T, usize N>
inline usize push(
        SPSC_Queue<T, N> *queue,
        Slice<const Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);
    if (items.size == 0) return 0;

    if constexpr (N == 0) {
        auto *tail = queue->_tail;
        if (tail && detail::write_spsc<true, T>(&tail->ring,
                {static_cast<T *>(tail->data), tail->capacity}, items)) [[likely]] {
            return items.size;
        }

        if (!is_valid(queue->allocator)) queue->allocator = get_allocator();
        const usize capacity = grow_capacity(tail ? tail->capacity : 0, items.size, 8);
        auto *block = detail::create_spsc_block(queue->allocator, capacity, sizeof(T), alignof(T));
        if (!block) return 0;
        copy(static_cast<T *>(block->data), items.data, items.size);
        block->ring.write  = items.size;
        queue->_tail       = block;
        atomic_store(tail ? &tail->next : &queue->_first, block, Memory_Order::RELEASE);
        return items.size;
    } else {
        return detail::write_spsc<false, T>(&queue->_ring, queue->data, items);
    }
}

// Uses existing storage only, even for growable queues.
template <Is_Trivial_Value T, usize N>
inline usize try_push(SPSC_Queue<T, N> *queue, Slice<const Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);

    if constexpr (N == 0) {
        auto *tail = queue->_tail;
        if (!tail || items.size == 0) return 0;
        return detail::write_spsc<false, T>(&tail->ring, {static_cast<T *>(tail->data), tail->capacity}, items);
    } else {
        return push(queue, items);
    }
}

// Keep C arrays from decaying to a pointer and converting to a single value such as bool.
template <Is_Trivial_Value T, usize N, usize Count>
inline usize push(SPSC_Queue<T, N> *queue, const T (&items)[Count]) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return push(queue, Slice<const T>{items});
}

template <Is_Trivial_Value T, usize N, usize Count>
inline usize try_push(SPSC_Queue<T, N> *queue, const T (&items)[Count]) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return try_push(queue, Slice<const T>{items});
}

template <Is_Trivial_Value T, usize N>
inline bool try_push(SPSC_Queue<T, N> *queue, const Identity<T> &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return try_push(queue, Slice<const T>{&value, 1}) != 0;
}

template <Is_Trivial_Value T, usize N>
inline void push(SPSC_Queue<T, N> *queue, const Identity<T> &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (push(queue, Slice<const T>{&value, 1}) == 0) [[unlikely]] {
        NOSTD_PANIC("SPSC queue is full!");
    }
}

namespace detail {

template <Is_Trivial_Value T, usize N>
inline usize pop_spsc(SPSC_Queue<T, N> *queue, Identity<T> *output, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (count == 0) return 0;

    if constexpr (N == 0) {
        if (!queue->_head) queue->_head = atomic_load(&queue->_first, Memory_Order::ACQUIRE);
        usize popped = 0;
        while (auto *block = queue->_head) {
            // Acquire the link before reading the final write position of a sealed ring.
            auto *next = atomic_load(&block->next, Memory_Order::ACQUIRE);
            popped += read_spsc(&block->ring, {static_cast<const T *>(block->data), block->capacity},
                    output ? output + popped : nullptr, count - popped);
            if (popped == count || !next) break;
            queue->_head = next;
        }
        return popped;
    } else {
        return read_spsc(&queue->_ring, queue->data, output, count);
    }
}

} // namespace detail

template <Is_Trivial_Value T, usize N>
inline T pop(SPSC_Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);

    const auto result = try_pop(queue);
    if (!result.popped) [[unlikely]] {
        NOSTD_PANIC("SPSC queue is empty!");
    }
    return result.value;
}

template <Is_Trivial_Value T, usize N>
inline usize pop(SPSC_Queue<T, N> *queue, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return detail::pop_spsc(queue, nullptr, count);
}

template <Is_Trivial_Value T, usize N>
inline usize pop(SPSC_Queue<T, N> *queue, Slice<Identity<T>> items) noexcept {
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);
    return detail::pop_spsc(queue, items.data, items.size);
}

template <Is_Trivial_Value T, usize N>
inline auto try_pop(SPSC_Queue<T, N> *queue) noexcept -> Queue_Pop_Result<T> {
    NOSTD_ASSERT(queue != nullptr);

    Queue_Pop_Result<T> result;
    result.popped = pop(queue, {&result.value, 1}) != 0;
    return result;
}

template <Is_Trivial_Value T, usize N>
inline usize try_pop(SPSC_Queue<T, N> *queue, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return pop(queue, count);
}

// Batch pops never wait. Both names return the number consumed.
template <Is_Trivial_Value T, usize N>
inline usize try_pop(SPSC_Queue<T, N> *queue, Slice<Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return pop(queue, items);
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
inline void format_one(Basic_Format_Buffer<Char> *buffer, const SPSC_Queue<T, N> &queue) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    bool comma = false;
    auto format_ring = [buffer, &comma](const detail::SPSC_Ring &ring, Slice<const T> storage) noexcept {
        usize index = ring.read < storage.size ? ring.read : ring.read - storage.size;
        const usize count = detail::spsc_distance(ring.read, ring.write, storage.size);
        for (usize i = 0; i < count; i += 1) {
            if (comma) append_ascii(buffer, ", ");
            format_argument(buffer, storage.data[index]);
            comma = true;
            if (++index == storage.size) index = 0;
        }
    };

    append(buffer, static_cast<Char>('['));
    if constexpr (N == 0) {
        for (auto *block = queue._head ? queue._head : queue._first; block; block = block->next) {
            format_ring(block->ring, {static_cast<const T *>(block->data), block->capacity});
        }
    } else {
        format_ring(queue._ring, queue.data);
    }
    append(buffer, static_cast<Char>(']'));
}

// Exact while idle. Growable queues scan retained rings.
// Concurrent pushes or pops can make these queries approximate.
template <Is_Trivial_Value T, usize N>
[[nodiscard]] inline usize get_size(const SPSC_Queue<T, N> &queue) noexcept;

template <Is_Trivial_Value T, usize N>
[[nodiscard]] inline bool is_empty(const SPSC_Queue<T, N> &queue) noexcept {
    return nostd::get_size(queue) == 0;
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] inline bool is_full(const SPSC_Queue<T, N> &queue) noexcept {
    return nostd::get_size(queue) >= N;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] inline usize get_size(const SPSC_Queue<T, N> &queue) noexcept {
    if constexpr (N == 0) {
        usize count = 0;
        auto *block = atomic_load(&queue._first, Memory_Order::ACQUIRE);
        while (block) {
            // Acquiring the link also observes the sealed ring's final write position.
            auto *next = atomic_load(&block->next, Memory_Order::ACQUIRE);
            count += detail::get_spsc_ring_size(block->ring, block->capacity);
            block = next;
        }
        return count;
    } else {
        return detail::get_spsc_ring_size(queue._ring, N);
    }
}

} // namespace nostd
