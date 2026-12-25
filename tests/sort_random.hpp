#pragma once

#include <nostd/assert.hpp>
#include <nostd/types.hpp>

namespace test {

[[nodiscard]] constexpr nostd::u64 next_u64(nostd::u64 *state) noexcept {
    NOSTD_ASSERT(state != nullptr);

    nostd::u64 value = *state;
    value ^= value << 13;
    value ^= value >> 7;
    value ^= value << 17;
    *state = value;
    return value;
}

} // namespace test
