#include <nostd/bucket_array.hpp>

#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/slice.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/bump.hpp>

#include "check.hpp"

using namespace nostd;

static constexpr bool bucket_array_works() noexcept {
    Bucket_Array<int> values = {.bucket_size = 2, .buckets = {}, .occupied = {}};
    init(&values);
    Bucket_Locator first;
    Bucket_Locator second;
    int *saved = append(&values, 4, &first);
    int *hole  = append(&values, 7, &second);
    append(&values, 3);
    append(&values, 2);
    append(&values, 1);
    if (find(values, first) != saved || *saved != 4) return false;
    if (!try_remove(&values, second) || find(&values, second) != nullptr) return false;
    if (try_remove(&values, second) || try_remove(&values, {99, 0})) return false;
    if (append(&values, 9) != hole || !try_remove(&values, second)) return false;

    if (&min(values) != &values[4] || &max(values) != saved) return false;
    if (contains(values, 9) || count(values, 9) != 0) return false;
    const auto match = find_index(values, 1);
    if (!match.found || match.index != 4 || !contains(values, 1)) return false;
    values[3] = 3;
    if (count(values, 3) != 2 || find_index(values, 3).index != 2) return false;
    values[3] = 2;
    if (*(begin(values) + 1) != 3 || *(end(values) - 4) != 4) return false;
    if (begin(values) - (-2) != end(values) + (-2)) return false;
    const auto &view = values;
    auto iterator   = begin(view);
    if (&(iterator += 4) != &iterator || iterator != end(view)) return false;
    if (&(iterator -= 4) != &iterator || iterator != begin(view)) return false;
    iterator -= -4;
    if (iterator != end(view)) return false;
    iterator += -4;
    if (iterator != begin(view)) return false;
    if (*iterator++ != 4 || *iterator != 3) return false;
    if (&--iterator != &iterator || iterator != begin(view)) return false;
    iterator = end(view);
    if (iterator-- != end(view) || *iterator != 1) return false;
    if (&++iterator != &iterator || iterator != end(view)) return false;
    iterator--;
    iterator++;
    if (iterator != end(view) || begin(view) + 4 != end(view)) return false;

    if (is_sorted(values)) return false;
    sort(&values);
    if (!is_sorted(values) || *saved != 1 || is_valid(values, second)) return false;
    constexpr auto even_first = [](int a, int b) { return a % 2 < b % 2; };
    stable_sort(&values, even_first);
    constexpr int expected[] = {2, 4, 1, 3};
    if (!is_sorted(values, even_first) || hash(values) != hash_range(expected, 4)) return false;
    clear(&values);
    if (!is_empty(values) || begin(values) != end(values)) return false;

    if (contains(values, 1) || count(values, 1) != 0 || find_index(values, 1).found) return false;
    if (append(&values, 42) != saved) return false;
    destroy(&values);
    return is_empty(values);
}

static_assert(bucket_array_works());

static constexpr bool bucket_indices_work() noexcept {
    Bucket_Array<int> values = {.bucket_size = 3, .buckets = {}, .occupied = {}};
    const Bucket_Array<int> &view = values;
    usize index = USIZE_MAX;
    Bucket_Locator locator;
    if (try_append(&values, 1, &index) || index != USIZE_MAX) return false;
    if (try_append(&values, 1) || !try_append(&values, Slice<int>{})) return false;
    if (try_get(view, 0) || try_remove(&values, USIZE_MAX)) return false;

    int *first = append(&values, 1, &index);
    if (index != 0 || first != &view[0] || !is_valid(view, index)) return false;
    if (!try_append(&values, 2, &locator) || locator.slot_index != 1) return false;
    const int extra[] = {3, 4};
    if (try_append(&values, extra) || values.size != 2) return false;
    if (!try_append(&values, 3, &index) || index != 2) return false;
    if (try_append(&values, 4, &locator) || locator.slot_index != 1) return false;
    if (!try_remove(&values, 1) || try_remove(&values, locator)) return false;
    if (is_valid(view, 1) || try_find(view, 1) || find(&values, locator)) return false;
    if (view[2] != 3 || try_get(&values, 2) != &values[2]) return false;
    if (try_find(&values, USIZE_MAX) || try_get(view, {0, 3})) return false;

    append(&values, extra);
    values[locator] = 20;
    values[3]       = 40;
    if (view[locator] != 20 || view[3] != 40 || find(view, 3) != &view[3]) return false;
    if (try_find(&values, locator) != &values[1] || try_find(view, locator) != &view[1]) return false;
    if (try_get(&values, locator) != find(&values, 1) || !try_remove(&values, {1, 0})) return false;
    int *fourth = append(&values, 4, &index);
    if (fourth != &values[3] || index != 3) return false;
    if (!try_remove(&values, 0) || !try_remove(&values, 3)) return false;
    constexpr int more[] = {5, 6, 7, 8};
    if (!try_append(&values, more) || values.size != 6) return false;
    if (&values[0] != first || values[0] != 5 || values[3] != 6 || values[5] != 8) return false;
    if (try_append(&values, 9) || values.size != 6) return false;
    destroy(&values);
    return true;
}

static_assert(bucket_indices_work());

static constexpr bool stable_slots_work() noexcept {
    Bucket_Array<int> values = {.bucket_size = 2, .buckets = {}, .occupied = {}};
    if (!is_full(values) || try_pop(&values).popped || try_insert(&values, 0, 1)) return false;
    int *first = insert(&values, 0, 1);
    int *hole  = append(&values, 2);
    int *third = insert(&values, {1, 0}, 3);
    if (is_full(values) || try_insert(&values, {1, 0}, 9) || try_insert(&values, {0, 2}, 9)) return false;
    if (try_insert(&values, 3, 4) != &values[3] || !is_full(values)) return false;

    remove_ordered(&values, {0, 1});
    remove_unordered(&values, 3);
    if (try_remove_ordered(&values, 1) || try_remove_unordered(&values, {1, 1})) return false;
    if (try_insert(&values, {0, 1}, *third) != hole || *hole != 3) return false;
    int *fourth = try_append(&values, 4);
    if (fourth != &values[3] || !is_full(values)) return false;
    if (first != &values[0] || *first != 1 || third != &values[2] || *third != 3) return false;

    remove(&values, 1);
    insert(&values, 4, 5);
    if (pop(&values) != 5 || !try_remove_ordered(&values, 3)) return false;
    const auto result = try_pop(&values);
    if (!result.popped || result.value != 3 || values.size != 1 || &values[0] != first) return false;
    remove(&values, {0, 0});
    if (try_pop(&values).popped || is_full(values)) return false;
    destroy(&values);
    return true;
}

static_assert(stable_slots_work());

static void check_bucket_size(usize size) {
    Bucket_Array<int> values = {.bucket_size = size, .buckets = {}, .occupied = {}};
    Bucket_Array<int> other;
    init(&values);
    init(&other);
    Bucket_Locator locator;
    int *first = append(&values, 0);
    append(&other, 0);
    for (int index = 1; index < 150; index += 1) {
        append(&values, index, &locator);
        append(&other, index);
        CHECK(locator.bucket_index == static_cast<usize>(index) / size);
        CHECK(locator.slot_index == static_cast<usize>(index) % size);
    }
    CHECK(values == other && hash(values) == hash(other));
    CHECK(find(values, {0, 0}) == first);
    CHECK(!try_remove(&values, {0, size}));
    CHECK(try_remove(&values, {0, 0}));
    CHECK(try_remove(&values, {1, 0}));
    append(&values, -1, &locator);
    CHECK(locator.bucket_index == 1 && locator.slot_index == 0);
    CHECK(append(&values, 0) == first);
    destroy(&values);
    destroy(&other);
}

static constexpr bool bucket_reserve_works() noexcept {
    Bucket_Array<int> values = {.bucket_size = 3, .buckets = {}, .occupied = {}};
    if (!try_reserve(&values, 0) || !is_full(values)) return false;
    reserve(&values, 4);
    if (!is_empty(values) || is_full(values) || values.occupied.size != 6) return false;

    constexpr int input[] = {1, 2, 3, 4};
    if (!try_append(&values, input)) return false;
    int *saved = &values[3];
    remove(&values, 1);
    if (!try_reserve(&values, 26) || !try_reserve(&values, 2)) return false;
    if (values.occupied.size != 27 || values.size != 3 || find(values, {1, 0}) != saved || *saved != 4) return false;

    usize index = USIZE_MAX;
    if (!try_append(&values, 2, &index) || index != 1) return false;
    for (usize slot = 4; slot < 27; slot += 1) {
        if (!try_append(&values, 5, &index) || index != slot) return false;
    }
    if (!is_full(values) || try_reserve(&values, USIZE_MAX) || values.size != 27) return false;
    destroy(&values);
    return true;
}

static_assert(bucket_reserve_works());

static void check_bucket_reserve_failure() {
    alignas(Bucket<int>) u8 storage[1024] = {};
    Bump bump;
    init(&bump, storage, sizeof(storage));
    Bucket_Array<int> values;
    init(&values, to_allocator(&bump));
    reserve(&values, 64);
    int *saved = append(&values, 42);
    CHECK(!try_reserve(&values, 256));
    CHECK(values.buckets.size == 1 && values.occupied.size == 64 && values.size == 1);
    CHECK(&values[0] == saved && *saved == 42);
    usize index = 0;
    CHECK(try_append(&values, 7, &index) != nullptr && index == 1);
    destroy(&values);
}

static constexpr bool bucket_array_batches() noexcept {
    Bucket_Array<int> values = {.bucket_size = 2, .buckets = {}, .occupied = {}};
    constexpr int input[] = {1, 2, 3, 4};
    insert(&values, 0, input);
    int *saved = &values[3];
    remove_ordered(&values, {0, 1}, 2);
    if (try_remove(&values, 0, 2) || !is_valid(values, 0)) return false;
    if (try_insert(&values, 1, input) || values.size != 2) return false;
    if (!try_insert(&values, {0, 1}, {input, 2}) || saved != &values[3] || *saved != 4) return false;
    int output[2] = {};
    if (!try_pop(&values, output) || output[0] != 4 || output[1] != 2) return false;
    insert(&values, 3, 4);
    if (try_pop(&values, 4) || !try_pop(&values, 2) || values.size != 1 || values[0] != 1) return false;
    pop(&values, 1);
    if (!is_empty(values)) return false;
    destroy(&values);
    return true;
}

static_assert(bucket_array_batches());

void test_bucket_array() {
    CHECK(bucket_reserve_works());
    check_bucket_reserve_failure();
    CHECK(bucket_array_batches());
    CHECK(bucket_array_works());
    CHECK(bucket_indices_work());
    CHECK(stable_slots_work());
    check_bucket_size(3);
    check_bucket_size(65);
    Bucket_Array<u8> bytes = {.bucket_size = 1, .buckets = {}, .occupied = {}};
    CHECK(to_string_view(format<8>("%", bytes)) == "[]");
    u8 *saved = append(&bytes, u8{0});
    for (u8 index = 1; index < 32; index += 1) {
        append(&bytes, index);
    }
    CHECK(saved == &*begin(bytes));
    CHECK(*saved == 0);
    clear(&bytes);
    append(&bytes, u8{1});
    append(&bytes, u8{2});
    fill(&bytes, u8{7});
    CHECK(bytes.size == 2 && *find(bytes, 0) == 7 && *find(bytes, 1) == 7);
    const u8 expected[] = {1, 2};
    CHECK(hash(bytes) != hash_range(expected, 2));
    CHECK(to_string_view(format<16>("%", bytes)) == "[7, 7]");
    destroy(&bytes);
}
