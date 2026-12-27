#include <nostd/spsc_queue.hpp>

#include <nostd/assert.hpp>
#include <nostd/panic.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>

namespace nostd::detail {

SPSC_Block *create_spsc_block(Allocator allocator, usize capacity, usize size, usize alignment) noexcept {
    const usize offset = align_forward(sizeof(SPSC_Block), alignment);
    usize bytes        = 0;
    if (capacity > USIZE_MAX / 2 || !multiply_sizes(capacity, size, &bytes) ||
        !add_sizes(bytes, offset, &bytes)) [[unlikely]] {
        NOSTD_ASSERT(false, "SPSC queue capacity overflow (%)!", capacity);
        NOSTD_PANIC("SPSC queue capacity overflow!");
        return nullptr;
    }

    if (alignment < alignof(SPSC_Block)) alignment = alignof(SPSC_Block);
    auto *block = static_cast<SPSC_Block *>(allocate_uninitialized(allocator, bytes, alignment));
    if (!block) [[unlikely]] {
        NOSTD_PANIC("SPSC queue allocation failed!");
        return nullptr;
    }

    *block = {
        .ring = {},
        .capacity = capacity,
        .data = reinterpret_cast<u8 *>(block) + offset
    };
    return block;
}

void destroy_spsc_blocks(Allocator allocator, SPSC_Block *block) noexcept {
    while (block) {
        auto *next = block->next;
        free(allocator, block);
        block = next;
    }
}

} // namespace nostd::detail
