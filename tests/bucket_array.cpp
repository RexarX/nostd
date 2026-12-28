#include <nostd/bucket_array.hpp>

#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/slice.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>

#include "check.hpp"

using namespace nostd;

static constexpr bool bucket_array_works() noexcept {
    Bucket_Array<int> values = {.bucket_size = 2, .buckets = {}, .occupied = {}};
    init(&values);
    Bucket_Locator first;
    Bucket_Locator second;
    int *saved = add(&values, 4, &first);
    int *hole  = add(&values, 7, &second);
    add(&values, 3);
    add(&values, 2);
    add(&values, 1);
    if (find(values, first) != saved || *saved != 4) return false;
    if (!remove(&values, second) || find(&values, second) != nullptr) return false;
    if (remove(&values, second) || remove(&values, {99, 0})) return false;
    if (add(&values, 9) != hole || !remove(&values, second)) return false;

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
    if (add(&values, 42) != saved) return false;
    destroy(&values);
    return is_empty(values);
}

static_assert(bucket_array_works());

static constexpr bool bucket_indices_work() noexcept {
    Bucket_Array<int> values = {.bucket_size = 3, .buckets = {}, .occupied = {}};
    const Bucket_Array<int> &view = values;
    usize index = USIZE_MAX;
    Bucket_Locator locator;
    if (try_add(&values, 1, &index) || index != USIZE_MAX) return false;
    if (try_append(&values, 1) || !try_append(&values, Slice<int>{})) return false;
    if (try_get(view, 0) || try_remove(&values, USIZE_MAX)) return false;

    int *first = append(&values, 1, &index);
    if (index != 0 || first != &view[0] || !is_valid(view, index)) return false;
    if (!try_add(&values, 2, &locator) || locator.slot_index != 1) return false;
    const int extra[] = {3, 4};
    if (try_append(&values, extra) || values.size != 2) return false;
    if (!try_append(&values, 3, &index) || index != 2) return false;
    if (try_add(&values, 4, &locator) || locator.slot_index != 1) return false;
    if (!remove(&values, 1) || try_remove(&values, locator)) return false;
    if (is_valid(view, 1) || try_find(view, 1) || find(&values, locator)) return false;
    if (view[2] != 3 || try_get(&values, 2) != &values[2]) return false;
    if (try_find(&values, USIZE_MAX) || try_get(view, {0, 3})) return false;

    append(&values, extra);
    values[locator] = 20;
    values[3]       = 40;
    if (view[locator] != 20 || view[3] != 40 || find(view, 3) != &view[3]) return false;
    if (try_find(&values, locator) != &values[1] || try_find(view, locator) != &view[1]) return false;
    if (try_get(&values, locator) != find(&values, 1) || !try_remove(&values, {1, 0})) return false;
    int *fourth = add(&values, 4, &index);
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

static void check_bucket_size(usize size) {
    Bucket_Array<int> values = {.bucket_size = size, .buckets = {}, .occupied = {}};
    Bucket_Array<int> other;
    init(&values);
    init(&other);
    Bucket_Locator locator;
    int *first = add(&values, 0);
    add(&other, 0);
    for (int index = 1; index < 150; index += 1) {
        add(&values, index, &locator);
        add(&other, index);
        CHECK(locator.bucket_index == static_cast<usize>(index) / size);
        CHECK(locator.slot_index == static_cast<usize>(index) % size);
    }
    CHECK(values == other && hash(values) == hash(other));
    CHECK(find(values, {0, 0}) == first);
    CHECK(!remove(&values, {0, size}));
    CHECK(remove(&values, {0, 0}));
    CHECK(remove(&values, {1, 0}));
    add(&values, -1, &locator);
    CHECK(locator.bucket_index == 1 && locator.slot_index == 0);
    CHECK(add(&values, 0) == first);
    destroy(&values);
    destroy(&other);
}

void test_bucket_array() {
    CHECK(bucket_array_works());
    CHECK(bucket_indices_work());
    check_bucket_size(3);
    check_bucket_size(65);
    Bucket_Array<u8> bytes = {.bucket_size = 1, .buckets = {}, .occupied = {}};
    CHECK(to_string_view(format<8>("%", bytes)) == "[]");
    u8 *saved = add(&bytes, u8{0});
    for (u8 index = 1; index < 32; index += 1) {
        add(&bytes, index);
    }
    CHECK(saved == &*begin(bytes));
    CHECK(*saved == 0);
    clear(&bytes);
    add(&bytes, u8{1});
    add(&bytes, u8{2});
    fill(&bytes, u8{7});
    CHECK(bytes.size == 2 && *find(bytes, 0) == 7 && *find(bytes, 1) == 7);
    const u8 expected[] = {1, 2};
    CHECK(hash(bytes) != hash_range(expected, 2));
    CHECK(to_string_view(format<16>("%", bytes)) == "[7, 7]");
    destroy(&bytes);
}
