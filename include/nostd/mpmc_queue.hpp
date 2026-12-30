#pragma once

#include <nostd/assert.hpp>
#include <nostd/atomic.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/platform.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/queue.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

namespace detail {

struct MPMC_Node {
    MPMC_Node *next      = nullptr;
    MPMC_Node *free_next = nullptr;
    void *data           = nullptr;
    usize references     = 1;
};

struct MPMC_Block;

struct MPMC_State {
    MPMC_Node *head    = nullptr;
    MPMC_Node *tail    = nullptr;
    MPMC_Node *spare   = nullptr;
    mutable usize size = 0;
};

struct MPMC_Storage {
    MPMC_Block *blocks = nullptr;
    Allocator allocator;
};

NOSTD_API void reserve_mpmc(
        MPMC_State *state,
        MPMC_Storage *storage,
        usize count,
        usize size,
        usize alignment) noexcept;

NOSTD_API void destroy_mpmc(MPMC_Storage *storage) noexcept;

[[nodiscard]] NOSTD_API usize push_mpmc(
        MPMC_State *state,
        MPMC_Storage *storage,
        MPMC_Node *slots,
        usize *used,
        usize capacity,
        const void *items,
        usize count,
        usize size,
        usize alignment) noexcept;

[[nodiscard]] NOSTD_API usize pop_mpmc(
        MPMC_State *state,
        void *items,
        usize count,
        usize size) noexcept;

} // namespace detail

// Do not copy or move the queue. The extra slot is the moving dummy head.
// Initialize, format and destroy only while idle. Nodes are recycled until destroy.
template <Is_Trivial_Value T, usize N = 0>
struct MPMC_Queue {
    T data[N + 1]                   = {};
    detail::MPMC_Node _nodes[N + 1] = {{.data = data}};
    detail::MPMC_State _state       = {
        .head = _nodes,
        .tail = _nodes
    };
    usize used                      = 0;
};

// Default construction uses the heap. A custom allocator must support concurrent
// producers. Growth has the progress guarantees of the supplied allocator.
template <Is_Trivial_Value T>
struct MPMC_Queue<T, 0> {
    T data                    = {};
    detail::MPMC_Node _dummy  = {.data = &data};
    detail::MPMC_State _state = {
        .head = &_dummy,
        .tail = &_dummy
    };
    detail::MPMC_Storage _storage;
};

template <Is_Trivial_Value T>
inline void init(MPMC_Queue<T> *queue, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(!queue->_storage.blocks);
    NOSTD_ASSERT(is_valid(allocator));

    queue->_storage.allocator = allocator;
    if (capacity) detail::reserve_mpmc(&queue->_state, &queue->_storage, capacity, sizeof(T), alignof(T));
}

template <Is_Trivial_Value T, usize N>
inline void destroy(MPMC_Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);

    if constexpr (N == 0) {
        detail::destroy_mpmc(&queue->_storage);
        queue->_dummy = {.data = &queue->data};
        queue->_state = {
            .head = &queue->_dummy,
            .tail = &queue->_dummy
        };
    } else {
        queue->_nodes[0] = {.data = queue->data};
        queue->_state    = {
            .head = queue->_nodes,
            .tail = queue->_nodes
        };
        queue->used      = 0;
    }
}

// Publishes the accepted prefix together. In-flight operations can temporarily
// hold slots in a fixed queue. Retry a short push after consumers make progress.
template <Is_Trivial_Value T, usize N>
inline usize push(
        MPMC_Queue<T, N> *queue,
        Slice<const Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);

    if constexpr (N == 0) {
        return detail::push_mpmc(&queue->_state, &queue->_storage, nullptr, nullptr, 0,
                items.data, items.size, sizeof(T), alignof(T));
    } else {
        return detail::push_mpmc(&queue->_state, nullptr, queue->_nodes, &queue->used, N,
                items.data, items.size, sizeof(T), alignof(T));
    }
}

// Keep C arrays from decaying to a pointer and converting to a single value such as bool.
template <Is_Trivial_Value T, usize N, usize Count>
inline usize push(MPMC_Queue<T, N> *queue, const T (&items)[Count]) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return push(queue, Slice<const T>{items});
}

template <Is_Trivial_Value T, usize N>
inline void push(MPMC_Queue<T, N> *queue, const Identity<T> &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    if (push(queue, Slice<const T>{&value, 1}) == 0) [[unlikely]] {
        NOSTD_PANIC("MPMC queue has no available slot!");
    }
}

// Uses existing storage only, even for growable queues.
template <Is_Trivial_Value T, usize N>
inline usize try_push(MPMC_Queue<T, N> *queue, Slice<const Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);

    if constexpr (N == 0) {
        return detail::push_mpmc(&queue->_state, nullptr, nullptr, nullptr, 0,
                items.data, items.size, sizeof(T), alignof(T));
    } else {
        return push(queue, items);
    }
}

template <Is_Trivial_Value T, usize N, usize Count>
inline usize try_push(MPMC_Queue<T, N> *queue, const T (&items)[Count]) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return try_push(queue, Slice<const T>{items});
}

template <Is_Trivial_Value T, usize N>
inline bool try_push(MPMC_Queue<T, N> *queue, const Identity<T> &value) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return try_push(queue, Slice<const T>{&value, 1}) != 0;
}

template <Is_Trivial_Value T, usize N>
inline T pop(MPMC_Queue<T, N> *queue) noexcept {
    NOSTD_ASSERT(queue != nullptr);

    const auto result = try_pop(queue);
    if (!result.popped) [[unlikely]] {
        NOSTD_PANIC("MPMC queue is empty!");
    }
    return result.value;
}

template <Is_Trivial_Value T, usize N>
inline usize pop(MPMC_Queue<T, N> *queue, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return detail::pop_mpmc(&queue->_state, nullptr, count, sizeof(T));
}

template <Is_Trivial_Value T, usize N>
inline usize pop(
        MPMC_Queue<T, N> *queue,
        Slice<Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);
    return detail::pop_mpmc(&queue->_state, items.data, items.size, sizeof(T));
}

template <Is_Trivial_Value T, usize N>
inline auto try_pop(MPMC_Queue<T, N> *queue) noexcept -> Queue_Pop_Result<T> {
    NOSTD_ASSERT(queue != nullptr);

    Queue_Pop_Result<T> result;
    result.popped = pop(queue, {&result.value, 1}) != 0;
    return result;
}

template <Is_Trivial_Value T, usize N>
inline usize try_pop(MPMC_Queue<T, N> *queue, usize count) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    return pop(queue, count);
}

template <Is_Trivial_Value T, usize N>
inline usize try_pop(MPMC_Queue<T, N> *queue, Slice<Identity<T>> items) noexcept {
    NOSTD_ASSERT(queue != nullptr);
    NOSTD_ASSERT(items.data != nullptr || items.size == 0);
    return pop(queue, items);
}

template <Is_Character Char, Is_Trivial_Value T, usize N>
inline void format_one(Basic_Format_Buffer<Char> *buffer, const MPMC_Queue<T, N> &queue) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    for (auto *node = queue._state.head->next; node; node = node->next) {
        format_argument(buffer, *static_cast<const T *>(node->data));
        if (node->next) append_ascii(buffer, ", ");
    }
    append(buffer, static_cast<Char>(']'));
}

// Exact while idle. During concurrent pushes or pops, these queries are approximate.
// The count can include batches awaiting publication and entries being removed.
template <Is_Trivial_Value T, usize N>
[[nodiscard]] inline usize get_size(const MPMC_Queue<T, N> &queue) noexcept;

template <Is_Trivial_Value T, usize N>
[[nodiscard]] inline bool is_empty(const MPMC_Queue<T, N> &queue) noexcept {
    return nostd::get_size(queue) == 0;
}

template <Is_Trivial_Value T, usize N>
    requires (N > 0)
[[nodiscard]] inline bool is_full(const MPMC_Queue<T, N> &queue) noexcept {
    return nostd::get_size(queue) >= N;
}

template <Is_Trivial_Value T, usize N>
[[nodiscard]] inline usize get_size(const MPMC_Queue<T, N> &queue) noexcept {
    return atomic_load(&queue._state.size, Memory_Order::RELAXED);
}

} // namespace nostd
