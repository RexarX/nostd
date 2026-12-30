#include <nostd/hash_table.hpp>

#include <nostd/types.hpp>
#include <nostd/chars.hpp>
#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/sort.hpp>
#include <nostd/string_view.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/arena.hpp>
#include <nostd/mem/bump.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/mem/temporary_storage.hpp>
#include <nostd/detail/hash_slots.hpp>

#include "check.hpp"

using namespace nostd;

namespace {

static_assert(detail::get_slot_count_for(45000000) == 67108864);
static_assert(!detail::load_exceeded(45000000, 67108864));

struct Ranked {
    s32 group = 0;
    s32 order = 0;
};

struct Label {
    s32 id  = 0;
    s32 tag = 0;
};

struct Constant_Hash {
    [[nodiscard]] constexpr u64 operator()(int) const noexcept {
        return 1;
    }
};

struct Case_Insensitive_Hash {
    [[nodiscard]] constexpr u64 operator()(String_View text) const noexcept {
        u64 result = FNV_64_OFFSET_BIAS;
        for (usize index = 0; index < text.size; index += 1) {
            const char lowered = to_lower(text[index]);
            result             = fnv1a_hash(&lowered, 1, result);
        }
        return result;
    }
};

struct Case_Insensitive_Equal {
    [[nodiscard]] constexpr bool operator()(String_View left, String_View right) const noexcept {
        if (left.size != right.size) return false;
        for (usize index = 0; index < left.size; index += 1) {
            if (to_lower(left[index]) != to_lower(right[index])) return false;
        }
        return true;
    }
};

struct Id_Hash {
    [[nodiscard]] constexpr u64 operator()(Label value) const noexcept {
        return hash(value.id);
    }
};

struct Id_Equal {
    [[nodiscard]] constexpr bool operator()(Label left, Label right) const noexcept {
        return left.id == right.id;
    }
};

[[nodiscard]] constexpr bool operator==(Ranked left, Ranked right) noexcept {
    return left.group == right.group && left.order == right.order;
}

[[nodiscard]] constexpr bool operator==(Label left, Label right) noexcept {
    return left.id == right.id && left.tag == right.tag;
}

[[nodiscard]] constexpr u64 hash(Ranked value) noexcept {
    return hash_fields(value.group, value.order);
}

[[nodiscard]] constexpr bool greater_int(const int &left, const int &right) noexcept {
    return right < left;
}

[[nodiscard]] constexpr bool group_less(const Ranked &left, const Ranked &right) noexcept {
    return left.group < right.group;
}

constexpr int comptime_hash_table() noexcept {
    int status = 1;
    Hash_Table<int, int> values;
    add(&values, 2, 20);
    add(&values, 1, 10);
    add(&values, 3, 30);
    if (!is_valid(values) || !contains(values, 1) || find(values, 1) == nullptr || *find(values, 1) != 10) status = 2;
    if (status == 1 && (is_empty(values) || min(values) != 1 || max(values) != 3 || count(values, 2) != 1)) status = 3;
    if (status == 1 && (count(values, 9) != 0 || is_sorted(values))) status = 4;
    if (status == 1 && to_string_view(format<64>("%", values)) != "{2: 20, 1: 10, 3: 30}") status = 5;

    const auto &view = values;
    auto iterator   = begin(view);
    static_assert(Is_Same<decltype(*iterator), const Hash_Table_Entry<int, int> &>);
    const auto mutable_iterator = begin(values);
    (*mutable_iterator).value = 21;
    if (*find(values, 2) != 21) status = 20;
    (*mutable_iterator).value = 20;
    if (&(iterator += 3) != &iterator || iterator != end(view)) status = 20;
    if (&(iterator -= 3) != &iterator || iterator != begin(view)) status = 20;
    iterator -= -3;
    if (iterator != end(view)) status = 20;
    iterator += -3;
    if (iterator != begin(view)) status = 20;
    if ((*iterator++).key != 2 || (*iterator).key != 1) status = 20;
    if (&--iterator != &iterator || iterator != begin(view)) status = 20;
    iterator = end(view);
    if (iterator-- != end(view) || (*(end(view) - 1)).key != 3 || iterator != end(view) - 1) status = 20;
    if (&++iterator != &iterator || iterator != end(view)) status = 20;
    iterator--;
    iterator++;
    if (iterator != end(view) || begin(view) + 3 != end(view)) status = 20;
    if (end(view) + (-3) != begin(view) || begin(view) - (-3) != end(view)) status = 20;

    int key_sum   = 0;
    int value_sum = 0;
    for (const Hash_Table_Entry<int, int> &entry : values) {
        key_sum += entry.key;
        value_sum += entry.value;
    }
    if (status == 1 && (key_sum != 6 || value_sum != 60)) status = 6;

    const u64 hashed = hash(values);
    sort(&values);
    if (status == 1 && (!is_sorted(values) || !is_valid(values) || hash(values) != hashed)) status = 7;
    if (status == 1 && (*find(values, 3) != 30 || to_string_view(format<64>("%", values)) != "{1: 10, 2: 20, 3: 30}")) {
        status = 8;
    }

    Hash_Table<int, int> copy;
    add(&copy, 3, 30);
    add(&copy, 1, 10);
    add(&copy, 2, 20);
    if (status == 1 && (values != copy || hash(values) != hash(copy))) status = 9;

    const Hash_Table_Remove<int> removed = try_remove(&values, 2);
    if (status == 1 && (!removed.removed || removed.value != 20 || contains(values, 2) || !is_valid(values))) status = 10;
    const Hash_Table_Remove<int> missing = try_remove(&values, 2);
    if (status == 1 && missing.removed) status = 11;

    const Hash_Table_Find_Or_Add<int> created = find_or_add(&values, 4);
    if (status == 1 && (!created.added || created.value == nullptr || *created.value != 0)) status = 12;
    *created.value = 40;
    const Hash_Table_Find_Or_Add<int> again = find_or_add(&values, 4);
    if (status == 1 && (again.added || again.value == nullptr || *again.value != 40)) status = 13;
    set(&values, 4, 41);
    set(&values, 5, 50);
    if (status == 1 && (*find(&values, 4) != 41 || *find(values, 5) != 50 || values.entries.size != 4)) status = 14;

    Hash_Table<int, int, Constant_Hash> collided;
    for (int key = 0; key < 8; key += 1) {
        add(&collided, key, key + 1);
    }
    bool collided_ok = is_valid(collided);
    for (int key = 0; key < 8; key += 1) {
        const int *value = find(collided, key);
        if (value == nullptr || *value != key + 1) collided_ok = false;
    }
    if (status == 1 && !collided_ok) status = 15;

    const usize kept_slots = values.slots.size;
    clear(&values);
    if (status == 1 && (!is_empty(values) || !is_valid(values) || count(values, 1) != 0 || values.slots.size != kept_slots)) {
        status = 16;
    }
    if (status == 1 && to_string_view(format<16>("%", values)) != "{}") status = 17;

    destroy(&collided);
    destroy(&copy);
    destroy(&values);
    return status;
}

} // namespace

static constexpr bool hash_table_batches() noexcept {
    Hash_Table<int, int> table;
    constexpr Hash_Table_Entry<int, int> input[] = {
        {.key = 1, .value = 10},
        {.key = 2, .value = 20},
        {.key = 1, .value = 30}
    };
    constexpr int keys[] = {1, 1, 4};
    if (try_add(&table, input) != 2 || *find(table, 1) != 10) return false;
    set(&table, input);
    if (*find(table, 1) != 30 || try_remove(&table, keys) != 1 || !is_valid(table)) return false;
    constexpr int rest[] = {2};
    remove(&table, rest);
    if (!is_empty(table)) return false;
    destroy(&table);
    return true;
}

static_assert(hash_table_batches());

void test_hash_table() {
    CHECK(hash_table_batches());
    CHECK(comptime_hash_table() == 1);

    Hash_Table<int, int> values;
    CHECK(is_empty(values));
    CHECK(is_valid(values));
    CHECK(is_sorted(values));
    CHECK(find(&values, 1) == nullptr);
    CHECK(count(values, 1) == 0);
    CHECK(to_string_view(format<16>("%", values)) == "{}");
    CHECK(hash(values) == hash(Hash_Table<int, int>{}));

    add(&values, 0, 10);
    add(&values, -1, 11);
    add(&values, 1, 12);
    CHECK(is_valid(values));
    CHECK(values.slots.size == HASH_TABLE_MIN_SLOTS);
    CHECK(is_power_of_two(values.slots.size));
    CHECK(*find(&values, 0) == 10);
    CHECK(*find(values, -1) == 11);
    *find(&values, 1) = 13;
    CHECK(*find(values, 1) == 13);
    CHECK(to_string_view(format<32>("%", values)) == "{0: 10, -1: 11, 1: 13}");
    destroy(&values);

    Hash_Table<int, int> grown;
    for (int key = 0; key < 11; key += 1) {
        add(&grown, key, key);
        CHECK(is_valid(grown));
    }
    CHECK(grown.slots.size == HASH_TABLE_MIN_SLOTS);
    CHECK(grown.entries.size * 100 < grown.slots.size * HASH_TABLE_LOAD_PERCENT);
    add(&grown, 11, 11);
    CHECK(grown.slots.size == HASH_TABLE_MIN_SLOTS * 2);
    CHECK(is_valid(grown));
    destroy(&grown);

    Hash_Table<int, int> many;
    for (int key = 0; key < 10000; key += 1) {
        add(&many, key, key * 2);
    }
    CHECK(is_power_of_two(many.slots.size));
    CHECK(many.slots.size >= HASH_TABLE_MIN_SLOTS);
    CHECK(many.entries.size * 100 < many.slots.size * HASH_TABLE_LOAD_PERCENT);
    bool all_found = true;
    for (int key = 0; key < 10000; key += 1) {
        const int *value = find(many, key);
        if (value == nullptr || *value != key * 2) {
            all_found = false;
            break;
        }
    }
    CHECK(all_found);
    CHECK(is_valid(many));
    destroy(&many);

    Hash_Table<int, int> churn;
    reserve(&churn, 16);
    const usize churn_slots = churn.slots.size;
    for (int round = 0; round < 50; round += 1) {
        add(&churn, round, round);
        CHECK(is_valid(churn));
        const Hash_Table_Remove<int> gone = try_remove(&churn, round);
        CHECK(gone.removed && gone.value == round);
        CHECK(is_valid(churn));
    }
    CHECK(is_empty(churn));
    CHECK(churn.slots.size == churn_slots);
    for (int key = 0; key < 10; key += 1) {
        add(&churn, key, key);
    }
    CHECK(churn.slots.size == churn_slots);
    CHECK(is_valid(churn));
    CHECK(contains(churn, 9));
    CHECK(!contains(churn, 10));
    destroy(&churn);

    Hash_Table<int, int> reserved;
    CHECK(!try_reserve(&reserved, USIZE_MAX));
    CHECK(try_reserve(&reserved, 20));
    const usize reserved_slots = reserved.slots.size;
    for (int key = 0; key < 20; key += 1) {
        add(&reserved, key, key);
    }
    CHECK(reserved.slots.size == reserved_slots);
    CHECK(is_valid(reserved));
    destroy(&reserved);

    Hash_Table<int, int> ordered;
    add(&ordered, 2, 20);
    add(&ordered, 1, 10);
    add(&ordered, 3, 30);
    add(&ordered, 4, 40);
    remove(&ordered, 4);
    CHECK(!is_sorted(ordered));
    const u64 ordered_hash = hash(ordered);
    sort(&ordered);
    CHECK(is_sorted(ordered));
    CHECK(is_valid(ordered));
    CHECK(hash(ordered) == ordered_hash);
    CHECK(to_string_view(format<64>("%", ordered)) == "{1: 10, 2: 20, 3: 30}");
    CHECK(*find(ordered, 2) == 20);
    stable_sort(&ordered, greater_int);
    CHECK(is_sorted(ordered, greater_int));
    CHECK(ordered.slots_filled == 4 && is_valid(ordered));
    CHECK(to_string_view(format<64>("%", ordered)) == "{3: 30, 2: 20, 1: 10}");
    destroy(&ordered);

    Hash_Table<Ranked, int> ranked;
    add(&ranked, Ranked{2, 1}, 1);
    add(&ranked, Ranked{1, 1}, 2);
    add(&ranked, Ranked{2, 2}, 3);
    add(&ranked, Ranked{1, 2}, 4);
    CHECK(contains(ranked, Ranked{1, 2}));
    CHECK(!contains(ranked, Ranked{1, 3}));
    CHECK(*find(ranked, Ranked{2, 1}) == 1);
    CHECK(is_valid(ranked));
    stable_sort(&ranked, group_less);
    CHECK(is_sorted(ranked, group_less));
    CHECK(is_valid(ranked));
    s32 groups[4] = {};
    s32 orders[4] = {};
    usize index   = 0;
    for (const Hash_Table_Entry<Ranked, int> &entry : ranked) {
        groups[index] = entry.key.group;
        orders[index] = entry.key.order;
        index += 1;
    }
    CHECK(index == 4);
    CHECK(groups[0] == 1 && orders[0] == 1);
    CHECK(groups[1] == 1 && orders[1] == 2);
    CHECK(groups[2] == 2 && orders[2] == 1);
    CHECK(groups[3] == 2 && orders[3] == 2);
    CHECK(*find(ranked, Ranked{2, 2}) == 3);
    destroy(&ranked);

    Hash_Table<int, int> left;
    Hash_Table<int, int> right;
    add(&left, 1, 2);
    add(&left, 3, 4);
    add(&right, 3, 4);
    add(&right, 1, 2);
    CHECK(left == right);
    CHECK(hash(left) == hash(right));
    set(&right, 1, 5);
    CHECK(left != right);
    CHECK(hash(left) != hash(right));
    destroy(&left);
    destroy(&right);

    Hash_Table<int, s64> wide;
    Hash_Table<int, int> narrow;
    add(&wide, 1, s64{4});
    add(&narrow, 1, 4);
    CHECK(wide == narrow);
    add(&wide, 2, s64{5});
    CHECK(wide != narrow);
    destroy(&wide);
    destroy(&narrow);

    Hash_Table<String_View, int, Case_Insensitive_Hash, Case_Insensitive_Equal> names;
    CHECK(try_add(&names, "Hello", 1) != nullptr);
    CHECK(try_add(&names, "HELLO", 3) == nullptr);
    CHECK(contains(names, "HELLO"));
    CHECK(*find(names, "hello") == 1);
    CHECK(count(names, "Hello") == 1);
    CHECK(count(names, "HELLO") == 0);
    int *updated = add(&names, "HELLO", 2);
    CHECK(updated == find(&names, "Hello"));
    CHECK(names.entries.size == 1);
    CHECK(*find(names, "Hello") == 2);
    CHECK(is_valid(names));
    destroy(&names);

    Hash_Table<int, int, Constant_Hash> collided;
    for (int key = 0; key < 32; key += 1) {
        add(&collided, key, key);
    }
    CHECK(is_valid(collided));
    bool collisions_found = true;
    for (int key = 0; key < 32; key += 1) {
        const int *value = find(collided, key);
        if (value == nullptr || *value != key) collisions_found = false;
    }
    CHECK(collisions_found);
    CHECK(try_remove(&collided, 15).removed);
    CHECK(!contains(collided, 15));
    CHECK(contains(collided, 31));
    CHECK(is_valid(collided));
    destroy(&collided);

    Hash_Table<Label, int, Id_Hash, Id_Equal> labels;
    add(&labels, Label{1, 10}, 5);
    CHECK(contains(labels, Label{1, 99}));
    CHECK(*find(labels, Label{1, 0}) == 5);
    CHECK(count(labels, Label{1, 10}) == 1);
    CHECK(count(labels, Label{1, 99}) == 0);
    set(&labels, Label{1, 4}, 6);
    CHECK(labels.entries.size == 1);
    CHECK(*find(labels, Label{1, 10}) == 6);
    CHECK(is_valid(labels));
    destroy(&labels);

    // Enough space for replacement slots, but no room to move the entries.
    constexpr usize SLOT_COUNT = HASH_TABLE_MIN_SLOTS + detail::get_slot_count_for(40);
    alignas(Hash_Table_Entry<int, int>) u8 storage[2 * sizeof(Hash_Table_Entry<int, int>) + SLOT_COUNT * sizeof(u32)] = {};
    Bump bump;
    init(&bump, storage, sizeof(storage));
    Hash_Table<int, int> limited;
    init(&limited, 2, to_allocator(&bump));
    add(&limited, 1, 42);
    const auto *entries = limited.entries.data;
    const auto *slots   = limited.slots.data;
    CHECK(!try_reserve(&limited, 40));
    CHECK(!try_shrink_to_fit(&limited));
    CHECK(limited.entries.data == entries && limited.slots.data == slots);
    CHECK(limited.entries.capacity == 2 && is_valid(limited) && *find(limited, 1) == 42);
    destroy(&limited);

    Hash_Table<int, int> fitted;
    for (int key = 0; key < 20; key += 1) {
        add(&fitted, key, key);
    }
    CHECK(fitted.slots.size > HASH_TABLE_MIN_SLOTS);
    for (int key = 0; key < 18; key += 1) {
        CHECK(try_remove(&fitted, key).removed);
    }
    const usize grown_slots = fitted.slots.size;
    CHECK(try_shrink_to_fit(&fitted));
    CHECK(fitted.slots.size < grown_slots);
    CHECK(fitted.slots.size == HASH_TABLE_MIN_SLOTS);
    CHECK(is_valid(fitted));
    CHECK(*find(&fitted, 18) == 18);
    CHECK(*find(&fitted, 19) == 19);
    clear(&fitted);
    shrink_to_fit(&fitted);
    CHECK(fitted.entries.data == nullptr);
    CHECK(fitted.slots.data == nullptr);
    CHECK(fitted.entries.capacity == 0);
    CHECK(fitted.slots.capacity == 0);
    add(&fitted, 6, 7);
    CHECK(*find(&fitted, 6) == 7);
    destroy(&fitted);

    Hash_Table<s64, int> wide_keys;
    add(&wide_keys, s64{7}, 70);
    CHECK(contains(wide_keys, 7));
    CHECK(*find(wide_keys, 7) == 70);
    CHECK(count(wide_keys, 7) == 1);
    const Hash_Table_Remove<int> wide_removed = try_remove(&wide_keys, 7);
    CHECK(wide_removed.removed && wide_removed.value == 70);
    CHECK(!contains(wide_keys, 7));
    destroy(&wide_keys);

    Hash_Table<String_View, int> words;
    add(&words, "hello", 1);
    CHECK(contains(words, "hello"));
    CHECK(*find(words, "hello") == 1);
    CHECK(try_remove(&words, "hello").removed);
    destroy(&words);

    Arena arena;
    Arena_Options options;
    options.initial_capacity = 4096;
    init(&arena, options);
    Hash_Table<int, int> from_arena;
    init_with_allocator(&from_arena, to_allocator(&arena));
    add(&from_arena, 4, 1);
    add(&from_arena, 1, 4);
    CHECK(*find(&from_arena, 4) == 1);
    CHECK(is_valid(from_arena));
    destroy(&from_arena);
    destroy(&arena);

    {
        NOSTD_TEMPORARY_SCOPE();
        NOSTD_PUSH_ALLOCATOR(get_temporary_allocator());
        Hash_Table<int, int> temporary;
        add(&temporary, 8, 3);
        add(&temporary, 3, 8);
        CHECK(*find(&temporary, 3) == 8);
        CHECK(temporary.slots.size == HASH_TABLE_MIN_SLOTS);
        CHECK(is_valid(temporary.entries.allocator));
        destroy(&temporary);
    }
    destroy_temporary_storage();

    Hash_Table<int, int> filled;
    add(&filled, 1, 10);
    add(&filled, 2, 20);
    fill(&filled, 9);
    CHECK(filled.entries.size == 2 && *find(filled, 1) == 9 && *find(filled, 2) == 9);
    destroy(&filled);
}
