#include <nostd/sort.hpp>

#include <nostd/algorithm.hpp>
#include <nostd/bit.hpp>
#include <nostd/meta.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>

#include "check.hpp"
#include "sort_random.hpp"

using namespace nostd;

namespace {

template <Is_Radix_Sortable T>
void check_scalar(usize size, u64 seed) noexcept {
    T *input = allocate_array_uninitialized<T>(3 * size);
    CHECK(input != nullptr || size == 0);
    if (input == nullptr && size != 0) return;
    T *expected = input + size;
    T *actual   = expected + size;
    u64 state   = seed;
    for (usize index = 0; index < size; index += 1) {
        const u64 bits = test::next_u64(&state);
        if constexpr (Is_Bool<T>) {
            input[index] = (bits & 1u) != 0;
        } else if constexpr (sizeof(T) == 1) {
            input[index] = bit_cast<T>(static_cast<u8>(bits));
        } else if constexpr (sizeof(T) == 2) {
            input[index] = bit_cast<T>(static_cast<u16>(bits));
        } else if constexpr (sizeof(T) == 4) {
            input[index] = bit_cast<T>(static_cast<u32>(bits));
        } else {
            input[index] = bit_cast<T>(bits);
        }
    }

    if (size > 0) copy(expected, input, size);
    heap_sort(expected, size);

    if (size > 0) copy(actual, input, size);
    sort(actual, size);
    CHECK(is_sorted(actual, size));
    CHECK(ranges_equal(actual, expected, size));

    if (size > 0) copy(actual, input, size);
    radix_sort(actual, size);
    CHECK(is_sorted(actual, size));
    CHECK(ranges_equal(actual, expected, size));

    nostd::free(input);
}

} // namespace

void test_sort_scalar() {
    constexpr usize scalar_sizes[] = {0, 1, 17, 64, 300, 1000};
    for (usize size : scalar_sizes) {
        check_scalar<u8>(size, 0x1111u);
        check_scalar<s8>(size, 0x2222u);
        check_scalar<u16>(size, 0x3333u);
        check_scalar<s16>(size, 0x4444u);
        check_scalar<u32>(size, 0x5555u);
        check_scalar<u64>(size, 0x6666u);
        check_scalar<s64>(size, 0x7777u);
        check_scalar<char>(size, 0x8888u);
        check_scalar<bool>(size, 0x9999u);
    }
    check_scalar<u8>(100000, 0xaaaa);
    check_scalar<u64>(100000, 0xbbbb);
    check_scalar<s64>(100000, 0xcccc);

    s8 extremes[] = {S8_MAX, S8_MIN, 0, -1, 1};
    counting_sort(extremes, 5);
    CHECK(extremes[0] == S8_MIN);
    CHECK(extremes[1] == -1);
    CHECK(extremes[2] == 0);
    CHECK(extremes[3] == 1);
    CHECK(extremes[4] == S8_MAX);

    char16 units[] = {char16{0x0100}, char16{0x00FF}, char16{0}, char16{0xFFFF}, char16{0x0100}};
    radix_sort(units, 5);
    CHECK(is_sorted(units, 5));
    CHECK(units[0] == char16{0});
    CHECK(units[4] == char16{0xFFFF});

    enum class Rank : s8 {
        LOW    = -5,
        MID    = 0,
        HIGH   = 2,
        HIGHER = 9,
    };
    Rank ranks[] = {Rank::HIGH, Rank::LOW, Rank::HIGHER, Rank::MID, Rank::LOW};
    radix_sort(ranks, 5);
    CHECK(ranks[0] == Rank::LOW);
    CHECK(ranks[1] == Rank::LOW);
    CHECK(ranks[2] == Rank::MID);
    CHECK(ranks[3] == Rank::HIGH);
    CHECK(ranks[4] == Rank::HIGHER);
    Rank unsorted[] = {Rank::HIGH, Rank::LOW, Rank::MID};
    sort(unsorted, 3, [](Rank left, Rank right) { return static_cast<s8>(left) < static_cast<s8>(right); });
    CHECK(unsorted[0] == Rank::LOW);
    CHECK(unsorted[2] == Rank::HIGH);

    const f32 negative_nan = bit_cast<f32>(0xFFC00001u);
    const f32 positive_nan = bit_cast<f32>(0x7FC00001u);
    f32 floats[] = {positive_nan, 1.0f, bit_cast<f32>(0xFF800000u), -0.0f, 0.0f, negative_nan, bit_cast<f32>(0x7F800000u), -2.0f};
    radix_sort(floats, 8);
    CHECK(bit_cast<u32>(floats[0]) == bit_cast<u32>(negative_nan));
    CHECK(bit_cast<u32>(floats[1]) == 0xFF800000u);
    CHECK(floats[2] == -2.0f);
    CHECK(bit_cast<u32>(floats[3]) == 0x80000000u);
    CHECK(bit_cast<u32>(floats[4]) == 0u);
    CHECK(floats[5] == 1.0f);
    CHECK(bit_cast<u32>(floats[6]) == 0x7F800000u);
    CHECK(bit_cast<u32>(floats[7]) == bit_cast<u32>(positive_nan));

    f32 finite[1000] = {};
    for (usize index = 0; index < 1000; index += 1) {
        finite[index] = static_cast<f32>(static_cast<s32>(index * 17 % 1000) - 500);
    }
    f32 finite_oracle[1000] = {};
    copy(finite_oracle, finite, 1000);
    heap_sort(finite_oracle, 1000);
    radix_sort(finite, 1000);
    CHECK(is_sorted(finite, 1000));
    CHECK(ranges_equal(finite, 1000, finite_oracle, 1000));

    f64 wide[] = {-0.0, 0.0, -1.0e300, 1.0e300, 0.0, bit_cast<f64>(0x7FF0000000000000ull)};
    const u64 signaling_nan = 0xFFF0000000000001ull;
    copy_memory(wide + 4, &signaling_nan, sizeof(signaling_nan));
    radix_sort(wide, 6);
    CHECK(bit_cast<u64>(wide[0]) == signaling_nan);
    CHECK(wide[1] == -1.0e300);
    CHECK(bit_cast<u64>(wide[2]) == 0x8000000000000000ull);
    CHECK(bit_cast<u64>(wide[3]) == 0ull);
    CHECK(wide[4] == 1.0e300);
    CHECK(bit_cast<u64>(wide[5]) == 0x7FF0000000000000ull);

    f32 kept[] = {0.0f, -0.0f, 1.0f, -1.0f};
    stable_sort(kept, 4);
    CHECK(kept[0] == -1.0f);
    CHECK(bit_cast<u32>(kept[1]) == 0u);
    CHECK(bit_cast<u32>(kept[2]) == 0x80000000u);
    CHECK(kept[3] == 1.0f);
}
