#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/bit.hpp>
#include <nostd/compiler.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/slice.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>

#include "check.hpp"
#include "sort_random.hpp"

using namespace nostd;

namespace {

struct Record {
    s32 key   = 0;
    s32 index = 0;
};

[[nodiscard]] constexpr bool operator<(Record left, Record right) noexcept {
    if (left.key < right.key) return true;
    if (right.key < left.key) return false;
    return left.index < right.index;
}

[[nodiscard]] constexpr bool operator==(Record left, Record right) noexcept {
    return left.key == right.key && left.index == right.index;
}

[[nodiscard]] constexpr bool record_key_less(const Record &left, const Record &right) noexcept {
    return left.key < right.key;
}

[[nodiscard]] constexpr bool descending(const s32 &left, const s32 &right) noexcept {
    return right < left;
}

void *fail_allocate(Allocator_Mode, usize, usize, usize, void *, void *) noexcept {
    return nullptr;
}

enum class Pattern : u8 {
    RANDOM,
    SORTED,
    REVERSED,
    EQUAL,
    ORGAN,
    SAWTOOTH,
    FEW,
};

void fill_pattern(s32 *data, usize size, Pattern pattern, u64 *state) noexcept {
    for (usize index = 0; index < size; index += 1) {
        const s32 at = static_cast<s32>(index);
        switch (pattern) {
            using enum Pattern;
            case RANDOM:
                data[index] = static_cast<s32>(test::next_u64(state) % 10007u) - 5000;
                break;
            case SORTED:
                data[index] = at;
                break;
            case REVERSED:
                data[index] = static_cast<s32>(size - index);
                break;
            case EQUAL:
                data[index] = 4;
                break;
            case ORGAN:
                data[index] = at < static_cast<s32>(size / 2) ? at : static_cast<s32>(size - index);
                break;
            case SAWTOOTH:
                data[index] = static_cast<s32>(index % 5);
                break;
            case FEW:
                data[index] = static_cast<s32>(index % 3) - 1;
                break;
        }
    }
    if (size > 2 && pattern == Pattern::RANDOM) {
        data[0]            = S32_MIN;
        data[size / 2]     = S32_MAX;
        data[size - 1]     = 0;
    }
}

void check_against(const s32 *input, usize size, const s32 *expected, void (*sort)(s32 *, usize)) noexcept {
    Array<s32> actual{};
    init(&actual, size);
    resize(&actual, size);
    if (size > 0) copy(actual.data, input, size);
    sort(actual.data, actual.size);
    CHECK(is_sorted(actual.data, actual.size));
    CHECK(ranges_equal(actual.data, actual.size, expected, size));
    destroy(&actual);
}

void check_s32_pattern(const s32 *input, usize size) noexcept {
    Array<s32> by_heap{};
    init(&by_heap, size);
    resize(&by_heap, size);
    if (size > 0) copy(by_heap.data, input, size);
    heap_sort(by_heap.data, by_heap.size);

    Array<s32> by_intro{};
    init(&by_intro, size);
    resize(&by_intro, size);
    if (size > 0) copy(by_intro.data, input, size);
    intro_sort(by_intro.data, by_intro.size);
    CHECK(ranges_equal(by_heap.data, by_heap.size, by_intro.data, by_intro.size));

    if (size <= 2048) {
        check_against(input, size, by_heap.data, insertion_sort<s32>);
    }
    check_against(input, size, by_intro.data, heap_sort<s32>);
    check_against(input, size, by_heap.data, quick_sort<s32>);
    check_against(input, size, by_heap.data, [](s32 *data, usize count) { merge_sort(data, count); });
    check_against(input, size, by_heap.data, intro_sort<s32>);
    check_against(input, size, by_heap.data, [](s32 *data, usize count) { tim_sort(data, count); });
    check_against(input, size, by_heap.data, [](s32 *data, usize count) { sort(data, count); });
    check_against(input, size, by_heap.data, [](s32 *data, usize count) { stable_sort(data, count); });
    if (size >= 2) {
        check_against(input, size, by_heap.data, [](s32 *data, usize count) { radix_sort(data, count); });
    }

    destroy(&by_heap);
    destroy(&by_intro);
}

void check_descending(const s32 *input, usize size) noexcept {
    Array<s32> expected{};
    init(&expected, size);
    resize(&expected, size);
    if (size > 0) copy(expected.data, input, size);
    insertion_sort(expected.data, expected.size, descending);

    auto check = [&](void (*sort)(s32 *, usize)) {
        Array<s32> actual{};
        init(&actual, size);
        resize(&actual, size);
        if (size > 0) copy(actual.data, input, size);
        sort(actual.data, actual.size);
        CHECK(is_sorted(actual.data, actual.size, descending));
        CHECK(ranges_equal(actual.data, actual.size, expected.data, expected.size));
        destroy(&actual);
    };
    check([](s32 *data, usize count) { insertion_sort(data, count, descending); });
    check([](s32 *data, usize count) { heap_sort(data, count, descending); });
    check([](s32 *data, usize count) { quick_sort(data, count, descending); });
    check([](s32 *data, usize count) { merge_sort(data, count, descending); });
    check([](s32 *data, usize count) { intro_sort(data, count, descending); });
    check([](s32 *data, usize count) { tim_sort(data, count, descending); });
    check([](s32 *data, usize count) { sort(data, count, descending); });
    check([](s32 *data, usize count) { stable_sort(data, count, descending); });
    destroy(&expected);
}

void check_stable(const Record *input, usize size) noexcept {
    Array<Record> expected{};
    init(&expected, size);
    resize(&expected, size);
    if (size > 0) copy(expected.data, input, size);
    insertion_sort(expected.data, expected.size, record_key_less);

    auto check = [&](void (*sort)(Record *, usize)) {
        Array<Record> actual{};
        init(&actual, size);
        resize(&actual, size);
        if (size > 0) copy(actual.data, input, size);
        sort(actual.data, actual.size);
        CHECK(ranges_equal(actual.data, actual.size, expected.data, expected.size));
        destroy(&actual);
    };
    check([](Record *data, usize count) { merge_sort(data, count, record_key_less); });
    check([](Record *data, usize count) { tim_sort(data, count, record_key_less); });
    check([](Record *data, usize count) { stable_sort(data, count, record_key_less); });
    destroy(&expected);
}

constexpr bool in_place_sorts() noexcept {
    constexpr s32 original[] = {3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5};
    constexpr usize count    = sizeof(original) / sizeof(original[0]);
    s32 data[count]          = {};

    copy(data, original, count);
    insertion_sort(data, count);
    if (!is_sorted(data, count) || data[0] != 1 || data[count - 1] != 9) return false;

    copy(data, original, count);
    heap_sort(data, count);
    if (!is_sorted(data, count) || data[0] != 1 || data[count - 1] != 9) return false;

    copy(data, original, count);
    quick_sort(data, count);
    if (!is_sorted(data, count) || data[0] != 1 || data[count - 1] != 9) return false;

    copy(data, original, count);
    intro_sort(data, count);
    if (!is_sorted(data, count) || data[0] != 1 || data[count - 1] != 9) return false;

    copy(data, original, count);
    sort(data, count);
    if (!is_sorted(data, count) || data[0] != 1 || data[count - 1] != 9) return false;

    copy(data, original, count);
    insertion_sort(data, count, descending);
    if (!is_sorted(data, count, descending) || data[0] != 9 || data[count - 1] != 1) return false;

    copy(data, original, count);
    quick_sort(data, count, descending);
    if (!is_sorted(data, count, descending) || data[0] != 9) return false;

    u8 bytes[] = {3, 1, 0, 255, 2, 128, 7};
    counting_sort(bytes, 7);
    if (!is_sorted(bytes, 7) || bytes[0] != 0 || bytes[6] != 255) return false;

    s8 signed_bytes[] = {0, -1, 127, S8_MIN, 1};
    counting_sort(signed_bytes, 5);
    if (signed_bytes[0] != S8_MIN || signed_bytes[1] != -1 || signed_bytes[2] != 0) return false;
    if (signed_bytes[3] != 1 || signed_bytes[4] != 127) return false;

    if (!is_sorted(static_cast<const s32 *>(nullptr), 0)) return false;
    s32 one[] = {4};
    sort(one, 1);
    merge_sort(one, 0);
    tim_sort(one, 0);
    radix_sort(one, 0);
    stable_sort(one, 0);
    if (one[0] != 4) return false;

    s32 pair[] = {2, 1};
    stable_sort(pair, 2);
    if (pair[0] != 1 || pair[1] != 2) return false;

    f32 zeros[] = {0.0f, -0.0f};
    stable_sort(zeros, 2);
    if (bit_cast<u32>(zeros[0]) != 0u) return false;
    if (bit_cast<u32>(zeros[1]) != 0x80000000u) return false;

    s32 slice_data[] = {3, 1, 2};
    sort(create_slice(slice_data, 3));
    if (!is_sorted(create_slice(static_cast<const s32 *>(slice_data), 3))) return false;
    return true;
}

#if NOSTD_HAS_CONSTEXPR_ALLOCATION
constexpr bool allocating_sorts() noexcept {
    s32 original[80] = {};
    for (usize index = 0; index < 80; index += 1) {
        original[index] = static_cast<s32>((index * 37) % 50) - static_cast<s32>(index % 7);
    }
    s32 oracle[80] = {};
    copy(oracle, original, 80);
    insertion_sort(oracle, 80);

    s32 data[80] = {};
    copy(data, original, 80);
    merge_sort(data, 80);
    if (!ranges_equal(data, 80, oracle, 80)) return false;

    copy(data, original, 80);
    tim_sort(data, 80);
    if (!ranges_equal(data, 80, oracle, 80)) return false;

    copy(data, original, 80);
    stable_sort(data, 80);
    if (!ranges_equal(data, 80, oracle, 80)) return false;

    copy(data, original, 80);
    radix_sort(data, 80);
    if (!ranges_equal(data, 80, oracle, 80)) return false;

    u32 words[40] = {};
    for (usize index = 0; index < 40; index += 1) {
        words[index] = static_cast<u32>(index * 2654435761u);
    }
    u32 word_oracle[40] = {};
    copy(word_oracle, words, 40);
    insertion_sort(word_oracle, 40);
    radix_sort(words, 40);
    return ranges_equal(words, 40, word_oracle, 40);
}
#endif

} // namespace

void test_sort() {
    CHECK(in_place_sorts());
#if NOSTD_HAS_CONSTEXPR_ALLOCATION
    CHECK(allocating_sorts());
#endif

    constexpr usize sizes[] = {0, 1, 2, 15, 16, 17, 31, 32, 33, 255, 256, 257, 1000, 100000};
    constexpr Pattern patterns[] = {
            Pattern::RANDOM,
            Pattern::SORTED,
            Pattern::REVERSED,
            Pattern::EQUAL,
            Pattern::ORGAN,
            Pattern::SAWTOOTH,
            Pattern::FEW,
    };
    u64 state = 0x123456789abcdefull;
    for (usize size : sizes) {
        for (Pattern pattern : patterns) {
            Array<s32> input{};
            init(&input, size);
            resize(&input, size);
            fill_pattern(input.data, input.size, pattern, &state);
            check_s32_pattern(input.data, input.size);
            destroy(&input);
        }
    }

    s32 mixed[] = {9, 8, 7, 1, 1, 2, 2, 0, -3, 4, 4, 9, -1, 8, 3};
    check_descending(mixed, sizeof(mixed) / sizeof(mixed[0]));

    Record crafted[130] = {};
    for (usize index = 0; index < 90; index += 1) {
        crafted[index] = {.key = static_cast<s32>(index), .index = static_cast<s32>(index)};
    }
    for (usize index = 0; index < 40; index += 1) {
        crafted[90 + index] = {.key = static_cast<s32>(index * 2), .index = static_cast<s32>(90 + index)};
    }
    check_stable(crafted, 130);

    Record low_then_high[130] = {};
    for (usize index = 0; index < 40; index += 1) {
        low_then_high[index] = {.key = static_cast<s32>(index * 2), .index = static_cast<s32>(index)};
    }
    for (usize index = 0; index < 90; index += 1) {
        low_then_high[40 + index] = {.key = static_cast<s32>(index), .index = static_cast<s32>(40 + index)};
    }
    check_stable(low_then_high, 130);

    Record many[400] = {};
    u64 record_state = 0xdecafbadc0ffeull;
    for (usize index = 0; index < 400; index += 1) {
        const s32 key = static_cast<s32>(test::next_u64(&record_state) % 23u) - 4;
        many[index]   = {.key = key, .index = static_cast<s32>(index)};
        if (index % 17 == 0 && index + 20 < 400) {
            for (usize step = 0; step < 20; step += 1) {
                many[index + step] = {.key = static_cast<s32>(20 - step), .index = static_cast<s32>(index + step)};
            }
        }
    }
    check_stable(many, 400);

    Record ordered[64] = {};
    for (usize index = 0; index < 64; index += 1) {
        ordered[index] = {.key = static_cast<s32>(63 - (index % 8)), .index = static_cast<s32>(index)};
    }
    sort(ordered, 64);
    CHECK(is_sorted(ordered, 64));
    for (usize index = 1; index < 64; index += 1) {
        if (ordered[index].key != ordered[index - 1].key) continue;
        CHECK(ordered[index - 1].index < ordered[index].index);
    }

    s32 fallback[300] = {};
    u64 fallback_state = 1;
    for (usize index = 0; index < 300; index += 1) {
        fallback[index] = static_cast<s32>(test::next_u64(&fallback_state));
    }
    s32 fallback_oracle[300] = {};
    copy(fallback_oracle, fallback, 300);
    heap_sort(fallback_oracle, 300);
    Allocator failing = {.proc = fail_allocate, .data = nullptr};
    s32 uniform[64] = {};
    radix_sort(uniform, 64, failing);
    CHECK(is_sorted(uniform, 64));
    sort(fallback, 300, failing);
    CHECK(is_sorted(fallback, 300));
    CHECK(ranges_equal(fallback, 300, fallback_oracle, 300));

    s32 raw[] = {4, 1, 3, 2, 2};
    Array<s32> array = create_array(create_slice(static_cast<const s32 *>(raw), 5));
    sort(&array);
    CHECK(is_sorted(array));
    CHECK(array[0] == 1);
    CHECK(array[4] == 4);
    stable_sort(&array, descending);
    CHECK(is_sorted(array, descending));
    CHECK(array[0] == 4);
    destroy(&array);

    Static_Array<s32, 8> fixed{};
    append(&fixed, s32{3});
    append(&fixed, s32{1});
    append(&fixed, s32{2});
    sort(&fixed);
    CHECK(is_sorted(fixed));
    CHECK(fixed[0] == 1 && fixed[2] == 3);

    s32 view_data[] = {5, 1, 4, 2};
    sort(create_slice(view_data, 4));
    CHECK(is_sorted(create_slice(static_cast<const s32 *>(view_data), 4)));
    stable_sort(create_slice(view_data, 4), descending);
    CHECK(is_sorted(create_slice(view_data, 4), descending));
}
