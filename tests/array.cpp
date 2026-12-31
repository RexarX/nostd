#include <nostd/array.hpp>

#include <nostd/types.hpp>
#include <nostd/algorithm.hpp>
#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/slice.hpp>
#include <nostd/sort.hpp>
#include <nostd/string_view.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/arena.hpp>
#include <nostd/mem/bump.hpp>
#include <nostd/mem/temporary_storage.hpp>

#include "check.hpp"

using namespace nostd;

namespace {

template <typename T>
concept Can_Reserve = requires(T *array) { reserve(array, 1); };

static_assert(Can_Reserve<Array<int>> && !Can_Reserve<Array<int, 4>>);

template <usize N>
void check_array_order() {
    Array<int, N> values;
    CHECK(is_sorted(values));
    CHECK(to_string_view(format<8>("%", values)) == "[]");
    CHECK(hash(values) == hash_range(static_cast<const int *>(nullptr), 0));

    constexpr int input[] = {4, 1, 3, 2};
    append(&values, input);
    CHECK(!is_sorted(values));
    CHECK(hash(values) == hash_range(input, 4));
    sort(&values);
    CHECK(is_sorted(values));
    CHECK(to_string_view(format<32>("%", values)) == "[1, 2, 3, 4]");

    constexpr auto even_first = [](int left, int right) { return left % 2 < right % 2; };
    stable_sort(&values, even_first);
    CHECK(is_sorted(values, even_first));
    constexpr int grouped[] = {2, 4, 1, 3};
    CHECK(to_slice(&values) == create_slice(grouped, 4));
    CHECK(hash(values) == hash_range(grouped, 4));
    if constexpr (N == 0) destroy(&values);
}

int sum_ints(Slice<int> values) {
    int sum = 0;
    for (int value : values) {
        sum += value;
    }
    return sum;
}

int sum_const_ints(Slice<const int> values) {
    int sum = 0;
    for (int value : values) {
        sum += value;
    }
    return sum;
}

consteval int comptime_fixed_array() noexcept {
    Array<int, 4> fixed;
    if (!try_append(&fixed, 1) || !try_append(&fixed, 2)) return 0;
    insert(&fixed, 0, fixed[1]);
    if (fixed[0] != 2 || fixed[1] != 1 || fixed[2] != 2) return 0;
    if (try_insert(&fixed, 4, 9) || !try_insert(&fixed, 0, fixed[1])) return 0;
    if (try_insert(&fixed, 0, 9) || fixed[0] != 1 || fixed[1] != 2 || fixed[2] != 1) return 0;
    if (!try_remove_ordered(&fixed, 0) || fixed[0] != 2 || fixed[1] != 1) return 0;
    if (!try_remove(&fixed, 1) || fixed[1] != 2) return 0;
    remove(&fixed, 0);
    if (!try_remove_unordered(&fixed, 0) || try_remove_unordered(&fixed, 0)) return 0;
    if (try_remove_ordered(&fixed, 0) || try_remove(&fixed, USIZE_MAX)) return 0;
    clear(&fixed);
    if (!try_append(&fixed, 6) || !try_append(&fixed, 7)) return 0;
    if (!try_append(&fixed, fixed)) return 0;
    if (fixed.size != 4 || fixed[0] != 6 || fixed[1] != 7 || fixed[2] != 6 || fixed[3] != 7) return 0;
    if (try_get(&fixed, 0) == nullptr || *try_get(&fixed, 0) != 6 || try_get(fixed, fixed.size) != nullptr) return 0;
    const Array_Pop_Result<int> popped = try_pop(&fixed);
    if (!popped.popped || popped.value != 7 || fixed.size != 3) return 0;
    clear(&fixed);
    const Array_Pop_Result<int> empty = try_pop(&fixed);
    if (empty.popped || empty.value != 0 || fixed.size != 0) return 0;
    return 1;
}

constexpr int comptime_array() noexcept {
    Array<int> values;
    for (int item = 1; item <= 8; item += 1) {
        append(&values, item);
    }
    if (values.size != 8 || values.capacity != ARRAY_MIN_CAPACITY) return 0;
    if (try_get(&values, 0) == nullptr || *try_get(&values, 0) != 1 || try_get(values, values.size) != nullptr) return 0;
    if (try_insert(&values, 0, 5) || values.size != 8 || values[0] != 1) return 0;
    append(&values, values[0]);
    if (values.size != 9 || values[8] != 1 || values.capacity != ARRAY_MIN_CAPACITY * 2) return 0;

    const usize before = values.size;
    append(&values, values);
    if (values.size != before * 2 || values[0] != 1 || values[before] != 1 || values[values.size - 1] != 1) return 0;

    insert(&values, 0, 42);
    if (values[0] != 42 || values[1] != 1) return 0;
    remove_ordered(&values, 0);
    if (values[0] != 1) return 0;
    remove_unordered(&values, 0);
    if (values[0] != 1) return 0;
    if (pop(&values) != 8) return 0;
    if (get_last(&values) == nullptr || *get_last(&values) != 7) return 0;

    if (get_first(&values) != values.data || get_first(Array<int, 4>{}) != nullptr) return 0;

    clear(&values);
    if (!is_empty(values)) return 0;
    const Array_Pop_Result<int> empty = try_pop(&values);
    if (empty.popped || values.size != 0) return 0;
    resize(&values, 2);
    if (values.size != 2 || values[0] != 0 || values[1] != 0) return 0;
    shrink_to_fit(&values);
    if (values.capacity != 2 || values[0] != 0 || values[1] != 0) return 0;
    clear(&values);
    shrink_to_fit(&values);
    if (values.data != nullptr || values.capacity != 0) return 0;
    destroy(&values);
    return comptime_fixed_array();
}

} // namespace

static constexpr bool array_batches() noexcept {
    Array<int, 6> values;
    constexpr int input[] = {1, 2, 3};
    insert(&values, 0, input);
    if (!try_insert(&values, 1, values) || try_insert(&values, 0, input)) return false;
    if (values[1] != 1 || values[3] != 3 || values[4] != 2) return false;
    if (try_remove(&values, 2, USIZE_MAX) || !try_remove_ordered(&values, 6, 0)) return false;
    remove_ordered(&values, 1, 2);
    if (values.size != 4 || values[1] != 3 || values[2] != 2) return false;
    remove(&values, 0, 2);
    int output[3] = {};
    if (try_pop(&values, output) || values.size != 2 || output[0] != 0) return false;
    pop(&values, {output, 2});
    if (output[0] != 3 || output[1] != 2 || !is_empty(values)) return false;
    Array<int> dynamic;
    init(&dynamic, 3);
    append(&dynamic, input);
    insert(&dynamic, 2, dynamic);
    if (dynamic.size != 6 || dynamic[2] != 1 || dynamic[5] != 3) return false;
    if (!try_remove_unordered(&dynamic, 2, 3) || dynamic[2] != 3) return false;
    if (try_pop(&dynamic, USIZE_MAX) || !try_pop(&dynamic, 0) || dynamic.size != 3) return false;
    pop(&dynamic, 2);
    if (dynamic.size != 1 || dynamic[0] != 1 || !try_pop(&dynamic, 1)) return false;
    destroy(&dynamic);
    return true;
}

static_assert(array_batches());

void test_array() {
    CHECK(array_batches());
    CHECK(comptime_array() == 1);
    check_array_order<0>();
    check_array_order<6>();

    Array<int> values;
    append(&values, 1);
    CHECK(values.size == 1);
    CHECK(values.capacity == ARRAY_MIN_CAPACITY);
    CHECK(is_valid(values.allocator));
    CHECK(values[0] == 1);
    for (int item = 2; item <= 8; item += 1) {
        append(&values, item);
    }
    CHECK(values.size == 8);
    CHECK(values.capacity == ARRAY_MIN_CAPACITY);
    append(&values, 9);
    CHECK(values.size == 9);
    CHECK(values.capacity == ARRAY_MIN_CAPACITY * 2);
    CHECK(values[8] == 9);

    append(&values, values[0]);
    CHECK(values[9] == 1);

    const int before_double = static_cast<int>(values.size);
    append(&values, values);
    CHECK(values.size == static_cast<usize>(before_double) * 2);
    CHECK(values[0] == 1);
    CHECK(values[before_double] == 1);

    insert(&values, 0, 7);
    CHECK(values[0] == 7);
    CHECK(values[1] == 1);
    insert(&values, values.size, 4);
    CHECK(values[values.size - 1] == 4);

    remove_ordered(&values, 0);
    CHECK(values[0] == 1);
    const int last = values[values.size - 1] = {};
    remove_unordered(&values, 0);
    CHECK(values[0] == last);

    const int expected_pop = values[values.size - 1] = {};
    CHECK(pop(&values) == expected_pop);

    clear(&values);
    CHECK(is_empty(values));
    CHECK(values.capacity > 0);
    resize(&values, 3);
    CHECK(values.size == 3);
    CHECK(values[0] == 0 && values[1] == 0 && values[2] == 0);

    int *raw = append_uninitialized(&values, 2);
    CHECK(raw != nullptr);
    raw[0] = 5;
    raw[1] = 6;
    CHECK(values.size == 5);
    CHECK(*get_last(&values) == 6);

    const Array<int> &read_only = values;
    CHECK(get_first(read_only) == read_only.data);
    CHECK(get_first(Array<int>{}) == nullptr);

    int total = 0;
    for (int item : values) {
        total += item;
    }
    CHECK(total == sum_ints(values));
    CHECK(sum_const_ints(values) == total);
    const Array<int> &frozen = values;
    CHECK(sum_const_ints(frozen) == total);
    Slice<int> view       = values;
    Slice<const int> view_const = frozen;
    CHECK(view.size == values.size);
    CHECK(view_const.size == values.size);
    CHECK(view[0] == values[0]);
    CHECK(contains(values, 5));
    CHECK(!contains(values, 99));
    CHECK(min(values) == 0);
    CHECK(max(values) == 6);
    CHECK(count(values, 0) == 3);
    Array<int> equal = create_array(to_slice(frozen));
    CHECK(equal == values);
    append(&equal, 1);
    CHECK(equal != values);
    destroy(&equal);
    const Find_Index five = find_index(values, 5);
    CHECK(five.found && values[five.index] == 5);

    destroy(&values);
    CHECK(values.data == nullptr);
    CHECK(values.size == 0);

    constexpr int source_items[] = {3, 4, 5};
    Array<int> copied = create_array(create_slice(source_items, 3));
    CHECK(copied.size == 3);
    CHECK(copied[0] == 3 && copied[2] == 5);
    destroy(&copied);

    Arena arena;
    Arena_Options options;
    options.initial_capacity = 4096;
    init(&arena, options);
    Array<int> from_arena;
    from_arena.allocator = to_allocator(&arena);
    init_with_allocator(&from_arena, {});
    CHECK(from_arena.allocator.data == &arena);
    append(&from_arena, 11);
    append(&from_arena, from_arena[0]);
    CHECK(from_arena.size == 2);
    CHECK(from_arena[0] == 11 && from_arena[1] == 11);
    destroy(&from_arena);
    destroy(&arena);

    Arena fixed;
    Arena_Options fixed_options;
    fixed_options.initial_capacity = 64;
    fixed_options.max_capacity     = 64;
    fixed_options.growth           = Arena_Growth::FIXED;
    init(&fixed, fixed_options);
    Array<int> tight;
    init_with_allocator(&tight, to_allocator(&fixed));
    CHECK(try_reserve(&tight, 2));
    CHECK(tight.capacity == 2);
    int *kept = tight.data;
    CHECK(!try_reserve(&tight, 64));
    CHECK(tight.data == kept);
    CHECK(tight.capacity == 2);
    CHECK(tight.size == 0);
    destroy(&tight);
    destroy(&fixed);

    Array<int> fitted;
    for (int item = 1; item <= 9; item += 1) {
        append(&fitted, item);
    }
    CHECK(fitted.capacity > fitted.size);
    for (int item = 0; item < 6; item += 1) {
        CHECK(pop(&fitted) == 9 - item);
    }
    CHECK(fitted.size == 3);
    shrink_to_fit(&fitted);
    CHECK(fitted.capacity == 3);
    CHECK(fitted[0] == 1 && fitted[1] == 2 && fitted[2] == 3);
    int *fitted_data = fitted.data;
    shrink_to_fit(&fitted);
    CHECK(fitted.data == fitted_data);
    CHECK(fitted.capacity == 3);
    clear(&fitted);
    shrink_to_fit(&fitted);
    CHECK(fitted.data == nullptr);
    CHECK(fitted.capacity == 0);
    append(&fitted, 4);
    CHECK(fitted[0] == 4);
    destroy(&fitted);

    Arena fit_arena;
    Arena_Options fit_options;
    fit_options.initial_capacity = 4096;
    init(&fit_arena, fit_options);
    Array<int> tail;
    init_with_allocator(&tail, to_allocator(&fit_arena));
    reserve(&tail, 32);
    for (int item = 0; item < 4; item += 1) {
        append(&tail, item);
    }
    int *tail_data = tail.data;
    shrink_to_fit(&tail);
    CHECK(tail.data == tail_data);
    CHECK(tail.capacity == 4);
    CHECK(tail[3] == 3);
    destroy(&tail);
    destroy(&fit_arena);

    alignas(int) u8 append_storage[64] = {};
    Bump append_bump;
    init(&append_bump, append_storage, sizeof(append_storage));
    Array<int> repeated;
    init(&repeated, 2, to_allocator(&append_bump));
    append(&repeated, 1);
    append(&repeated, 2);
    append(&repeated, {repeated.data + 1, 1});
    CHECK(repeated.size == 3 && repeated[2] == 2);
    CHECK(get_used_bytes(append_bump) == repeated.capacity * sizeof(int));
    destroy(&repeated);

    alignas(int) u8 blocked_storage[sizeof(int) * 5] = {};
    Bump blocked_bump;
    init(&blocked_bump, blocked_storage, sizeof(blocked_storage));
    Array<int> blocked;
    init_with_allocator(&blocked, to_allocator(&blocked_bump));
    CHECK(try_reserve(&blocked, 4));
    for (int item = 1; item <= 4; item += 1) {
        append(&blocked, item);
    }
    CHECK(pop(&blocked) == 4);
    CHECK(allocate_array<int>(to_allocator(&blocked_bump), 1) != nullptr);
    int *blocked_data = blocked.data;
    CHECK(!try_shrink_to_fit(&blocked));
    CHECK(blocked.data == blocked_data);
    CHECK(blocked.capacity == 4);
    CHECK(blocked.size == 3);
    CHECK(blocked[0] == 1 && blocked[2] == 3);
    destroy(&blocked);

    {
        NOSTD_TEMPORARY_SCOPE();
        NOSTD_PUSH_ALLOCATOR(get_temporary_allocator());
        Array<int> temporary;
        append(&temporary, 8);
        CHECK(temporary[0] == 8);
        CHECK(temporary.capacity == ARRAY_MIN_CAPACITY);
        destroy(&temporary);
    }
    destroy_temporary_storage();

    Array<int, 2> fixed_values;
    CHECK(is_empty(fixed_values));
    CHECK(!is_full(fixed_values));
    CHECK(get_capacity(fixed_values) == 2);
    CHECK(try_append(&fixed_values, 1));
    CHECK(try_append(&fixed_values, 2));
    CHECK(!try_append(&fixed_values, 3));
    CHECK(is_full(fixed_values));
    CHECK(fixed_values.size == 2);
    CHECK(fixed_values[0] == 1 && fixed_values[1] == 2);
    CHECK(sum_ints(fixed_values) == 3);
    CHECK(sum_const_ints(fixed_values) == 3);
    const Array<int, 2> &frozen_fixed = fixed_values;
    CHECK(sum_const_ints(frozen_fixed) == 3);
    Slice<const int> fixed_view = frozen_fixed;
    CHECK(fixed_view.size == 2 && fixed_view[1] == 2);

    remove_ordered(&fixed_values, 0);
    CHECK(fixed_values.size == 1 && fixed_values[0] == 2);
    CHECK(try_append(&fixed_values, 9));
    CHECK(pop(&fixed_values) == 9);
    insert(&fixed_values, 0, 4);
    CHECK(fixed_values[0] == 4 && fixed_values[1] == 2);
    resize(&fixed_values, 1);
    CHECK(fixed_values.size == 1 && fixed_values[0] == 4);
    clear(&fixed_values);
    CHECK(is_empty(fixed_values));

    constexpr int extra[] = {6, 7};
    CHECK(try_append(&fixed_values, extra));
    CHECK(fixed_values.size == 2);
    CHECK(fixed_values[0] == 6 && fixed_values[1] == 7);
    CHECK(min(fixed_values) == 6);
    CHECK(max(fixed_values) == 7);
    CHECK(count(fixed_values, 6) == 1);
    Array<int, 4> wider;
    CHECK(try_append(&wider, 6));
    CHECK(try_append(&wider, 7));
    CHECK(fixed_values == wider);
    CHECK(!try_append(&fixed_values, {extra, 1}));

    Array<int, 0> dynamic;
    CHECK(!try_append(&dynamic, 6));
    CHECK(!try_append(&dynamic, frozen_fixed));
    CHECK(try_append(&dynamic, Slice<int>{}));
    CHECK(dynamic.data == nullptr && dynamic.size == 0 && dynamic.capacity == 0);
    CHECK(!is_valid(dynamic.allocator));

    reserve(&dynamic, 2);
    int *storage = dynamic.data;
    CHECK(try_append(&dynamic, 6));
    CHECK(!try_append(&dynamic, frozen_fixed));
    CHECK(dynamic.size == 1 && dynamic[0] == 6);
    CHECK(try_append(&dynamic, {extra + 1, 1}));
    CHECK(!try_append(&dynamic, 8));
    CHECK(dynamic.data == storage && get_capacity(dynamic) == 2);
    CHECK(dynamic == fixed_values && wider == dynamic);
    clear(&wider);
    append(&wider, frozen_fixed);
    *append_uninitialized(&wider, 1) = 8;
    CHECK(wider != dynamic && wider[2] == 8);
    fill(&dynamic, 4);
    CHECK(dynamic.size == 2 && dynamic[0] == 4 && dynamic[1] == 4);
    fill(&wider, 9);
    CHECK(wider.size == 3 && wider[0] == 9 && wider[2] == 9);
    destroy(&dynamic);
}
