#include <nostd/linked_list.hpp>

#include <nostd/types.hpp>
#include <nostd/array.hpp>
#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/sort.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/arena.hpp>
#include <nostd/mem/temporary_storage.hpp>
#include <nostd/string_view.hpp>

#include "check.hpp"

using namespace nostd;

namespace {

struct Tagged {
    int key = 0;
    int tag = 0;
};

struct Key_Less {
    [[nodiscard]] constexpr bool operator()(const Tagged &left, const Tagged &right) const noexcept {
        return left.key < right.key;
    }
};

constexpr int comptime_linked_list() noexcept {
    Linked_List<int> values;
    for (int item = 1; item <= 4; item += 1) {
        if (append(&values, item) == 0) return 0;
    }
    const u32 extra = prepend(&values, *get_value(values, get_first(values)));
    if (extra == 0 || values.size != 5) return 0;
    if (pop_first(&values) != 1 || pop_last(&values) != 4) return 0;

    auto iterator = begin(values);
    if (&(iterator += 3) != &iterator || iterator != end(values)) return 0;
    if (&(iterator -= 3) != &iterator || iterator != begin(values)) return 0;
    iterator -= -3;
    if (iterator != end(values)) return 0;
    iterator += -3;
    if (iterator != begin(values)) return 0;
    if (*iterator++ != 1 || *iterator != 2) return 0;
    if (&--iterator != &iterator || iterator != begin(values)) return 0;
    iterator = end(values);
    if (iterator-- != end(values) || *iterator != 3) return 0;
    if (&++iterator != &iterator || iterator != end(values)) return 0;
    iterator--;
    iterator++;
    if (iterator != end(values) || begin(values) + 3 != end(values)) return 0;
    if (end(values) + (-3) != begin(values) || begin(values) - (-3) != end(values)) return 0;
    if (end(values) - 3 != begin(values)) return 0;

    constexpr int expected[] = {1, 2, 3};
    if (hash(values) != hash_range(expected, 3)) return 0;
    if (min(values) != 1 || max(values) != 3 || count(values, 2) != 1 || !is_sorted(values)) return 0;
    shrink_to_fit(&values);
    if (values.nodes.capacity != values.nodes.size || hash(values) != hash_range(expected, 3)) return 0;

    Linked_List<int> same;
    if (append(&same, 1) == 0 || append(&same, 2) == 0 || append(&same, 3) == 0) return 0;
    if (!(values == same)) return 0;
    if (append(&same, 9) == 0) return 0;
    if (values == same) return 0;

    const u32 removed = get_first(values);
    if (!is_live_node(values, removed) || try_get_value(values, removed) == nullptr) return 0;
    remove(&values, removed);
    if (is_live_node(values, removed) || try_get_value(values, removed) != nullptr) return 0;
    if (try_get_value(&values, 0) != nullptr) return 0;
    const u32 reused = append(&values, 8);
    if (reused != removed) return 0;

    const Linked_List_Pop_Result<int> popped = try_pop_first(&values);
    if (!popped.popped || popped.value != 2 || values.size != 2) return 0;

    clear(&values);
    if (!is_empty(values) || get_first(values) != 0 || begin(values) != end(values)) return 0;
    const Linked_List_Pop_Result<int> empty_first = try_pop_first(&values);
    const Linked_List_Pop_Result<int> empty_last  = try_pop_last(&values);
    if (empty_first.popped || empty_last.popped || values.size != 0) return 0;
    if (!is_sorted(values)) return 0;

    Linked_List<int> mixed;
    if (append(&mixed, 3) == 0 || append(&mixed, 1) == 0 || append(&mixed, 2) == 0) return 0;
    if (min(mixed) != 1 || max(mixed) != 3 || is_sorted(mixed)) return 0;
    const u32 mixed_first = get_first(mixed);
    sort(&mixed);
    if (get_first(mixed) != mixed_first || *get_value(mixed, mixed_first) != 1 || !is_sorted(mixed)) return 0;
    destroy(&mixed);

    destroy(&values);
    destroy(&same);
    return 1;
}

} // namespace

static constexpr bool linked_list_batches() noexcept {
    Linked_List<int> list;
    constexpr int input[] = {1, 2};
    int output[2] = {};
    if (try_append(&list, input)) return false;
    reserve(&list, 6);
    const u32 middle = append(&list, 3);
    if (!try_prepend(&list, input) || !try_insert_after(&list, middle, input)) return false;
    if (try_insert_before(&list, middle, input) || list.size != 5) return false;
    if (try_remove(&list, get_last(list), 2) || !try_remove(&list, middle, 3)) return false;
    if (!try_append(&list, input) || !try_pop_first(&list, output) || output[0] != 1 || output[1] != 2) return false;
    insert_before(&list, get_first(list), input);
    pop_last(&list, output);
    if (output[0] != 2 || output[1] != 1 || list.size != 2) return false;
    append(&list, input);
    if (try_pop_last(&list, 5) || !try_pop_first(&list, 2)) return false;
    pop_last(&list, 1);
    if (list.size != 1 || pop_first(&list) != 1 || !try_append(&list, input)) return false;
    destroy(&list);
    return true;
}

static_assert(linked_list_batches());

void test_linked_list() {
    CHECK(linked_list_batches());
    CHECK(comptime_linked_list() == 1);
    Linked_List<int> values;
    CHECK(is_empty(values));
    const Linked_List_Pop_Result<int> empty_pop = try_pop_first(&values);
    CHECK(!empty_pop.popped && values.size == 0);
    CHECK(get_first(values) == 0);
    CHECK(get_last(values) == 0);
    CHECK(to_string_view(format<64>("%", values)) == "[]");
    CHECK(hash(values) == hash_range(static_cast<const int *>(nullptr), 0));

    for (int item = 1; item <= 9; item += 1) {
        CHECK(append(&values, item) != 0);
    }
    CHECK(values.size == 9);
    CHECK(values.nodes.capacity > ARRAY_MIN_CAPACITY);
    CHECK(is_valid(values.nodes.allocator));
    const u32 first = prepend(&values, *get_value(&values, get_first(values)));
    CHECK(first != 0);
    CHECK(*get_value(values, first) == 1);
    CHECK(try_get_value(&values, first) != nullptr && *try_get_value(&values, first) == 1);
    CHECK(try_get_value(values, 0) == nullptr);
    CHECK(values.size == 10);

    const u32 after = insert_after(&values, first, 7);
    const u32 before = insert_before(&values, get_last(values), 8);
    CHECK(*get_value(values, after) == 7);
    CHECK(*get_value(values, before) == 8);
    CHECK(get_next(values, get_last(values)) == 0);
    CHECK(get_previous(values, get_first(values)) == 0);

    constexpr int expected[] = {1, 7, 1, 2, 3, 4, 5, 6, 7, 8, 8, 9};
    CHECK(hash(values) == hash_range(expected, 12));
    CHECK(to_string_view(format<64>("%", values)) == "[1, 7, 1, 2, 3, 4, 5, 6, 7, 8, 8, 9]");

    int total = 0;
    int seen  = 0;
    for (int item : values) {
        total += item;
        seen += 1;
    }
    CHECK(seen == 12);
    CHECK(total == 61);

    u32 backward = get_last(values);
    int backward_count = 0;
    while (backward != 0) {
        backward_count += 1;
        backward = get_previous(values, backward);
    }
    CHECK(backward_count == 12);

    const u32 found = find_node(values, 4);
    CHECK(found != 0);
    CHECK(*get_value(values, found) == 4);
    CHECK(contains(values, 4));
    const u32 removed = found;
    remove(&values, removed);
    CHECK(!contains(values, 4));
    const u32 reused = append(&values, 4);
    CHECK(reused == removed);
    CHECK(*get_value(&values, reused) == 4);

    Linked_List<s64> widened;
    for (const int item : expected) {
        if (item == 4) continue;
        CHECK(append(&widened, static_cast<s64>(item)) != 0);
    }
    CHECK(append(&widened, s64{4}) != 0);
    CHECK(values == widened);
    CHECK(append(&widened, s64{1}) != 0);
    CHECK(values != widened);
    destroy(&widened);

    CHECK(pop_first(&values) == 1);
    CHECK(pop_last(&values) == 4);
    *get_value(&values, get_first(values)) = 70;
    CHECK(*get_value(values, get_first(values)) == 70);

    Linked_List<u8> bytes;
    CHECK(append(&bytes, u8{1}) != 0);
    CHECK(append(&bytes, u8{2}) != 0);
    CHECK(append(&bytes, u8{3}) != 0);
    constexpr u8 raw[] = {1, 2, 3};
    CHECK(hash(bytes) == hash_range(raw, 3));
    CHECK(to_string_view(format<32>("%", bytes)) == "[1, 2, 3]");
    destroy(&bytes);

    const usize capacity = values.nodes.capacity;
    clear(&values);
    CHECK(is_empty(values));
    CHECK(get_first(values) == 0);
    CHECK(values.nodes.capacity == capacity);
    CHECK(values.nodes.size == 0 && values.free_head == 0);
    CHECK(append(&values, 5) != 0);
    destroy(&values);
    CHECK(values.nodes.data == nullptr);

    Linked_List<int> limited;
    reserve(&limited, 3);
    const u32 middle     = append(&limited, 2);
    const u32 left_node  = try_insert_before(&limited, middle, 1);
    const u32 right_node = try_insert_after(&limited, middle, 3);
    CHECK(left_node != 0 && left_node == get_first(limited) && right_node != 0 && right_node == get_last(limited));
    CHECK(!try_insert_before(&limited, left_node, 0) && !try_insert_after(&limited, right_node, 4));
    CHECK(try_remove(&limited, middle) && !try_remove(&limited, middle));
    CHECK(!try_insert_before(&limited, middle, 0) && !try_insert_after(&limited, 0, 4));
    CHECK(try_insert_after(&limited, left_node, 2) == middle && is_sorted(limited));
    destroy(&limited);

    Linked_List<int> fitted;
    CHECK(!try_reserve(&fitted, USIZE_MAX));
    CHECK(try_reserve(&fitted, 32));
    const u32 kept = append(&fitted, 1);
    const u32 next = append(&fitted, 2);
    CHECK(fitted.nodes.capacity > fitted.nodes.size);
    CHECK(try_shrink_to_fit(&fitted));
    CHECK(fitted.nodes.capacity == fitted.nodes.size);
    CHECK(*get_value(&fitted, kept) == 1);
    CHECK(*get_value(&fitted, next) == 2);
    remove(&fitted, kept);
    shrink_to_fit(&fitted);
    CHECK(fitted.nodes.capacity == fitted.nodes.size);
    CHECK(*get_value(&fitted, next) == 2);
    destroy(&fitted);

    Linked_List<int> reserved;
    reserve(&reserved, 32);
    CHECK(reserved.nodes.capacity > 0);
    shrink_to_fit(&reserved);
    CHECK(reserved.nodes.data == nullptr);
    CHECK(reserved.nodes.capacity == 0);
    CHECK(append(&reserved, 5) != 0);
    CHECK(pop_first(&reserved) == 5);
    destroy(&reserved);

    Arena arena;
    Arena_Options options;
    options.initial_capacity = 4096;
    init(&arena, options);
    Linked_List<int> from_arena;
    init_with_allocator(&from_arena, to_allocator(&arena));
    CHECK(append(&from_arena, 11) != 0);
    CHECK(prepend(&from_arena, *get_value(from_arena, get_first(from_arena))) != 0);
    CHECK(pop_first(&from_arena) == 11);
    CHECK(pop_last(&from_arena) == 11);
    destroy(&from_arena);
    destroy(&arena);

    {
        NOSTD_TEMPORARY_SCOPE();
        NOSTD_PUSH_ALLOCATOR(get_temporary_allocator());
        Linked_List<int> temporary;
        CHECK(append(&temporary, 8) != 0);
        CHECK(*get_value(temporary, get_first(temporary)) == 8);
        destroy(&temporary);
    }
    destroy_temporary_storage();

    Linked_List<int> mixed;
    CHECK(append(&mixed, 4) != 0);
    CHECK(append(&mixed, 1) != 0);
    CHECK(append(&mixed, 3) != 0);
    CHECK(append(&mixed, 2) != 0);
    CHECK(append(&mixed, 2) != 0);
    CHECK(min(mixed) == 1);
    CHECK(max(mixed) == 4);
    CHECK(count(mixed, 2) == 2);
    CHECK(!is_sorted(mixed));
    const u32 mixed_first = get_first(mixed);
    sort(&mixed);
    CHECK(get_first(mixed) == mixed_first);
    CHECK(*get_value(mixed, mixed_first) == 1);
    CHECK(is_sorted(mixed));
    const auto descending = [](const int &left, const int &right) noexcept {
        return right < left;
    };
    stable_sort(&mixed, descending);
    CHECK(is_sorted(mixed, descending));
    CHECK(*get_value(mixed, mixed_first) == 4);
    destroy(&mixed);

    Linked_List<Tagged> tagged;
    const u32 tagged_first  = append(&tagged, {.key = 1, .tag = 2});
    const u32 tagged_second = append(&tagged, {.key = 1, .tag = 1});
    const u32 tagged_third  = append(&tagged, {.key = 0, .tag = 3});
    CHECK(tagged_first != 0 && tagged_second != 0 && tagged_third != 0);
    stable_sort(&tagged, Key_Less{});
    CHECK(get_first(tagged) == tagged_first);
    CHECK(get_next(tagged, tagged_first) == tagged_second);
    CHECK(get_next(tagged, tagged_second) == tagged_third);
    CHECK(get_value(tagged, tagged_first)->key == 0 && get_value(tagged, tagged_first)->tag == 3);
    CHECK(get_value(tagged, tagged_second)->key == 1 && get_value(tagged, tagged_second)->tag == 2);
    CHECK(get_value(tagged, tagged_third)->key == 1 && get_value(tagged, tagged_third)->tag == 1);
    CHECK(is_sorted(tagged, Key_Less{}));
    destroy(&tagged);

    Linked_List<int> filled;
    CHECK(append(&filled, 1) != 0 && append(&filled, 2) != 0);
    fill(&filled, 8);
    CHECK(filled.size == 2 && *get_value(filled, get_first(filled)) == 8);
    CHECK(*get_value(filled, get_next(filled, get_first(filled))) == 8);
    destroy(&filled);
}
