#include <nostd/mpmc_queue.hpp>

#include <nostd/assert.hpp>
#include <nostd/atomic.hpp>
#include <nostd/panic.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/aligned_alloc.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>

namespace nostd::detail {

struct MPMC_Block {
    MPMC_Block *next = nullptr;
};

namespace {

void recycle(MPMC_State *state, MPMC_Node *first, MPMC_Node *last) noexcept {
    auto *spare = atomic_load(&state->spare);
    do {
        last->free_next = spare;
    } while (!atomic_compare_exchange_weak(&state->spare, &spare, first));
}

bool drop_references(MPMC_Node *node, usize count) noexcept {
    if (atomic_sub(&node->references, count) == count) {
        atomic_store(&node->references, usize{1}, Memory_Order::RELEASE);
        return true;
    }
    return false;
}

void unpin_node(MPMC_State *state, MPMC_Node *node) noexcept {
    if (drop_references(node, 1)) recycle(state, node, node);
}

// Storage stays mapped until destroy. Pin before inspecting links and recheck
// the source. A pinned node cannot leave and reenter the same list (ABA).
MPMC_Node *pin_node(MPMC_State *state, MPMC_Node **source) noexcept {
    while (auto *node = atomic_load(source)) {
        usize refs = atomic_load(&node->references);
        if (!refs || !atomic_compare_exchange_weak(&node->references, &refs, refs + 1)) continue;
        if (atomic_load(source) == node) return node;
        unpin_node(state, node);
    }
    return nullptr;
}

MPMC_Node *take_spare(MPMC_State *state) noexcept {
    while (auto *node = pin_node(state, &state->spare)) {
        auto *expected = node;
        // Transfer both the list reference and our pin to the new queue entry.
        if (atomic_compare_exchange(&state->spare, &expected, node->free_next)) return node;
        unpin_node(state, node);
    }
    return nullptr;
}

MPMC_Node *grow_mpmc(MPMC_Storage *storage, usize count, usize size, usize alignment) noexcept {
    usize offset = 0;
    usize bytes  = 0;
    if (!multiply_sizes(count, sizeof(MPMC_Node), &offset) ||
        !add_sizes(offset, sizeof(MPMC_Block), &offset) ||
        !multiply_sizes(count, size, &bytes) ||
        !add_sizes(align_forward(offset, alignment), bytes, &bytes)) [[unlikely]] {
        NOSTD_ASSERT(false, "MPMC queue capacity overflow (%)!", count);
        NOSTD_PANIC("MPMC queue capacity overflow!");
        return nullptr;
    }

    offset = align_forward(offset, alignment);
    if (alignment < alignof(MPMC_Node)) alignment = alignof(MPMC_Node);
    const Allocator allocator = is_valid(storage->allocator) ? storage->allocator : HEAP_ALLOCATOR;
    auto *block = static_cast<MPMC_Block *>(allocate_uninitialized(allocator, bytes, alignment));
    if (!block) [[unlikely]] {
        NOSTD_PANIC("MPMC queue allocation failed!");
        return nullptr;
    }

    auto *nodes = reinterpret_cast<MPMC_Node *>(block + 1);
    auto *data  = reinterpret_cast<u8 *>(block) + offset;
    for (usize i = 0; i < count; i += 1) {
        nodes[i] = {
            .free_next = i + 1 < count ? nodes + i + 1 : nullptr,
            .data = data + i * size
        };
    }
    block->next = atomic_load(&storage->blocks);
    while (!atomic_compare_exchange_weak(&storage->blocks, &block->next, block)) {}
    return nodes;
}

// Michael-Scott enqueue. Any participant can advance a lagging tail after the
// link CAS, so a suspended publisher cannot prevent another operation.
static void publish(MPMC_State *state, MPMC_Node *first, MPMC_Node *last) noexcept {
    while (true) {
        auto *tail        = pin_node(state, &state->tail);
        auto *expected    = tail;
        MPMC_Node *next   = nullptr;
        const bool linked = atomic_compare_exchange(&tail->next, &next, first);
        atomic_compare_exchange(&state->tail, &expected, linked ? last : next);
        unpin_node(state, tail);
        if (linked) return;
    }
}

}

void reserve_mpmc(
        MPMC_State *state,
        MPMC_Storage *storage,
        usize count,
        usize size,
        usize alignment) noexcept {
    auto *nodes = grow_mpmc(storage, count, size, alignment);
    if (nodes) recycle(state, nodes, nodes + count - 1);
}

void destroy_mpmc(MPMC_Storage *storage) noexcept {
    const Allocator allocator = is_valid(storage->allocator) ? storage->allocator : HEAP_ALLOCATOR;
    while (auto *block = storage->blocks) {
        storage->blocks = block->next;
        free(allocator, block);
    }
    *storage = {};
}

usize push_mpmc(
        MPMC_State *state,
        MPMC_Storage *storage,
        MPMC_Node *slots,
        usize *used,
        usize capacity,
        const void *items,
        usize count,
        usize size,
        usize alignment) noexcept {
    MPMC_Node *first = nullptr;
    MPMC_Node *last  = nullptr;
    MPMC_Node *fresh = nullptr;
    usize pushed     = 0;
    for (; pushed < count; pushed += 1) {
        auto *node = fresh ? nullptr : take_spare(state);
        if (!node && storage && !fresh) {
            const usize remaining = count - pushed;
            const usize batch     = remaining < 64 ? 64 : remaining;
            fresh = grow_mpmc(storage, batch, size, alignment);
            if (!fresh) break;
            if (batch > remaining) recycle(state, fresh + remaining, fresh + batch - 1);
        }
        if (fresh) {
            node             = fresh++;
            node->references = 2;
        } else if (!node) {
            // A growable queue without a storage argument can only reuse spare nodes.
            if (!slots) break;
            usize index = atomic_load(used);
            while (index < capacity && !atomic_compare_exchange_weak(used, &index, index + 1)) {}
            if (index == capacity) break;
            node  = slots + index + 1;
            *node = {
                .data = static_cast<u8 *>(slots->data) + (index + 1) * size,
                .references = 2
            };
        }
        copy_memory(node->data, static_cast<const u8 *>(items) + pushed * size, size);
        atomic_store(&node->next, nullptr, Memory_Order::RELAXED);
        if (last) atomic_store(&last->next, node, Memory_Order::RELEASE);
        else first = node;
        last = node;
    }
    if (first) {
        // Count the batch before consumers can remove it.
        atomic_add(&state->size, pushed, Memory_Order::RELAXED);
        publish(state, first, last);
    }
    return pushed;
}

usize pop_mpmc(MPMC_State *state, void *items, usize count, usize size) noexcept {
    if (!count) return 0;
    while (true) {
        auto *head = pin_node(state, &state->head);
        auto *tail = atomic_load(&state->tail);
        auto *next = atomic_load(&head->next);
        if (!next) {
            unpin_node(state, head);
            return 0;
        }
        if (head == tail) {
            atomic_compare_exchange(&state->tail, &tail, next);
            unpin_node(state, head);
            continue;
        }

        // Never move head past tail. A competing pop invalidates the entire
        // traversal, so inspect only atomic links until we own the prefix.
        auto *last   = next;
        usize popped = 1;
        while (last != tail && popped < count) {
            auto *after = atomic_load(&last->next);
            if (!after) break;
            last = after;
            popped += 1;
        }
        auto *expected = head;
        if (!atomic_compare_exchange(&state->head, &expected, last)) {
            unpin_node(state, head);
            continue;
        }
        atomic_sub(&state->size, popped, Memory_Order::RELAXED);

        // Each entry owns a payload reference and a dummy-head reference.
        // The last node becomes the next dummy even if its copy is still pending.
        MPMC_Node *spare = drop_references(head, 2) ? head : nullptr;
        MPMC_Node *end   = spare;
        for (usize i = 0; i < popped; i += 1) {
            auto *node = next;
            if (node != last) next = atomic_load(&node->next, Memory_Order::RELAXED);
            if (items) copy_memory(static_cast<u8 *>(items) + i * size, node->data, size);
            if (drop_references(node, node == last ? 1 : 2)) {
                if (!end) end = node;
                node->free_next = spare;
                spare           = node;
            }
        }
        if (spare) recycle(state, spare, end);
        return popped;
    }
}

} // namespace nostd::detail
