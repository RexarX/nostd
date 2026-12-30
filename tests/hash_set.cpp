#include <nostd/hash_set.hpp>

#include <nostd/types.hpp>
#include <nostd/chars.hpp>
#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/sort.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/mem/arena.hpp>
#include <nostd/mem/temporary_storage.hpp>
#include <nostd/string_view.hpp>
#include <nostd/detail/hash_slots.hpp>

#include "check.hpp"

using namespace nostd;

namespace {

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

constexpr int comptime_hash_set() noexcept {
    int status = 1;
    Hash_Set<int> values;
    if (!try_add(&values, 2) || !try_add(&values, 1) || !try_add(&values, 3)) status = 2;
    static_assert(Is_Same<decltype(*begin(values)), const int &>);
    if (status == 1 && try_add(&values, 1)) status = 3;
    if (status == 1 && (!is_valid(values) || !contains(values, 1) || find(values, 1) == nullptr || *find(values, 1) != 1)) {
        status = 4;
    }
    if (status == 1 && (min(values) != 1 || max(values) != 3 || count(values, 2) != 1 || count(values, 9) != 0)) status = 5;
    if (status == 1 && (is_sorted(values) || to_string_view(format<32>("%", values)) != "{2, 1, 3}")) status = 6;

    const auto &view = values;
    auto iterator   = begin(view);
    if (&(iterator += 3) != &iterator || iterator != end(view)) status = 20;
    if (&(iterator -= 3) != &iterator || iterator != begin(view)) status = 20;
    iterator -= -3;
    if (iterator != end(view)) status = 20;
    iterator += -3;
    if (iterator != begin(view)) status = 20;
    if (*iterator++ != 2 || *iterator != 1) status = 20;
    if (&--iterator != &iterator || iterator != begin(view)) status = 20;
    iterator = end(view);
    if (iterator-- != end(view) || *(end(view) - 1) != 3 || iterator != end(view) - 1) status = 20;
    if (&++iterator != &iterator || iterator != end(view)) status = 20;
    iterator--;
    iterator++;
    if (iterator != end(view) || begin(view) + 3 != end(view)) status = 20;
    if (end(view) + (-3) != begin(view) || begin(view) - (-3) != end(view)) status = 20;

    int key_sum = 0;
    for (const int key : values) {
        key_sum += key;
    }
    if (status == 1 && key_sum != 6) status = 7;

    const u64 hashed = hash(values);
    sort(&values);
    if (status == 1 && (!is_sorted(values) || !is_valid(values) || hash(values) != hashed)) status = 8;
    if (status == 1 && (find(values, 3) == nullptr || to_string_view(format<32>("%", values)) != "{1, 2, 3}")) status = 9;

    Hash_Set<int> copy;
    if (!try_add(&copy, 3) || !try_add(&copy, 1) || !try_add(&copy, 2)) status = 10;
    if (status == 1 && (values != copy || hash(values) != hash(copy))) status = 11;
    if (status == 1 && (!try_remove(&values, 2) || contains(values, 2) || !is_valid(values))) status = 12;
    if (status == 1 && try_remove(&values, 2)) status = 13;

    const usize kept_slots = values.slots.size;
    clear(&values);
    if (status == 1 && (!is_empty(values) || !is_valid(values) || values.slots.size != kept_slots)) status = 14;
    if (status == 1 && to_string_view(format<8>("%", values)) != "{}") status = 15;

    destroy(&copy);
    destroy(&values);
    return status;
}

} // namespace

static constexpr bool hash_set_batches() noexcept {
    Hash_Set<int> set;
    constexpr int input[] = {1, 2, 1, 3};
    constexpr int keys[]  = {1, 1, 4};
    if (try_add(&set, input) != 3 || try_remove(&set, keys) != 1) return false;
    add(&set, keys);
    if (set.entries.size != 4 || !is_valid(set)) return false;
    remove(&set, {input, 2});
    if (contains(set, 1) || contains(set, 2) || !is_valid(set)) return false;
    destroy(&set);
    return true;
}

static_assert(hash_set_batches());

void test_hash_set() {
    CHECK(hash_set_batches());
    CHECK(comptime_hash_set() == 1);

    Hash_Set<int> values;
    CHECK(is_empty(values));
    CHECK(is_valid(values));
    CHECK(is_sorted(values));
    CHECK(find(&values, 1) == nullptr);
    CHECK(count(values, 1) == 0);
    CHECK(to_string_view(format<8>("%", values)) == "{}");
    CHECK(hash(values) == hash(Hash_Set<int>{}));

    add(&values, 0);
    CHECK(try_add(&values, -1));
    CHECK(try_add(&values, 1));
    CHECK(!try_add(&values, 0));
    CHECK(values.entries.size == 3);
    CHECK(values.slots.size == HASH_TABLE_MIN_SLOTS);
    CHECK(is_power_of_two(values.slots.size));
    const int *stored = find(&values, 0);
    CHECK(stored != nullptr && stored == &values.entries.data[0].key);
    CHECK(to_string_view(format<32>("%", values)) == "{0, -1, 1}");
    destroy(&values);

    Hash_Set<int> grown;
    for (int key = 0; key < 11; key += 1) {
        CHECK(try_add(&grown, key));
        CHECK(is_valid(grown));
    }
    CHECK(grown.slots.size == HASH_TABLE_MIN_SLOTS);
    CHECK(try_add(&grown, 11));
    CHECK(grown.slots.size == HASH_TABLE_MIN_SLOTS * 2);
    CHECK(is_valid(grown));
    destroy(&grown);

    Hash_Set<int> many;
    for (int key = 0; key < 10000; key += 1) {
        CHECK(try_add(&many, key));
    }
    CHECK(is_power_of_two(many.slots.size));
    CHECK(many.entries.size * 100 < many.slots.size * HASH_TABLE_LOAD_PERCENT);
    bool all_found = true;
    for (int key = 0; key < 10000; key += 1) {
        if (!contains(many, key)) {
            all_found = false;
            break;
        }
    }
    CHECK(all_found);
    CHECK(is_valid(many));
    destroy(&many);

    Hash_Set<int> churn;
    reserve(&churn, 16);
    const usize churn_slots = churn.slots.size;
    for (int round = 0; round < 50; round += 1) {
        CHECK(try_add(&churn, round));
        CHECK(is_valid(churn));
        CHECK(try_remove(&churn, round));
        CHECK(is_valid(churn));
    }
    CHECK(is_empty(churn));
    CHECK(churn.slots.size == churn_slots);
    for (int key = 0; key < 10; key += 1) {
        CHECK(try_add(&churn, key));
    }
    CHECK(churn.slots.size == churn_slots);
    CHECK(contains(churn, 9));
    CHECK(!contains(churn, 10));
    destroy(&churn);

    Hash_Set<int> reserved;
    CHECK(!try_reserve(&reserved, USIZE_MAX));
    CHECK(try_reserve(&reserved, 20));
    const usize reserved_slots = reserved.slots.size;
    for (int key = 0; key < 20; key += 1) {
        CHECK(try_add(&reserved, key));
    }
    CHECK(reserved.slots.size == reserved_slots);
    CHECK(is_valid(reserved));
    destroy(&reserved);

    Hash_Set<int> ordered;
    CHECK(try_add(&ordered, 2));
    CHECK(try_add(&ordered, 1));
    CHECK(try_add(&ordered, 3));
    CHECK(try_add(&ordered, 4));
    remove(&ordered, 4);
    CHECK(!is_sorted(ordered));
    const u64 ordered_hash = hash(ordered);
    sort(&ordered);
    CHECK(is_sorted(ordered));
    CHECK(hash(ordered) == ordered_hash);
    CHECK(to_string_view(format<32>("%", ordered)) == "{1, 2, 3}");
    stable_sort(&ordered, greater_int);
    CHECK(is_sorted(ordered, greater_int));
    CHECK(ordered.slots_filled == 4 && is_valid(ordered));
    CHECK(to_string_view(format<32>("%", ordered)) == "{3, 2, 1}");
    destroy(&ordered);

    Hash_Set<Ranked> ranked;
    CHECK(try_add(&ranked, Ranked{2, 1}));
    CHECK(try_add(&ranked, Ranked{1, 1}));
    CHECK(try_add(&ranked, Ranked{2, 2}));
    CHECK(try_add(&ranked, Ranked{1, 2}));
    CHECK(!try_add(&ranked, Ranked{1, 2}));
    CHECK(contains(ranked, Ranked{1, 2}));
    CHECK(!contains(ranked, Ranked{1, 3}));
    const Ranked *found = find(ranked, Ranked{1, 2});
    CHECK(found != nullptr && found->order == 2);
    CHECK(is_valid(ranked));
    stable_sort(&ranked, group_less);
    CHECK(is_sorted(ranked, group_less));
    s32 seen[4] = {};
    usize index = 0;
    for (const Ranked key : ranked) {
        seen[index] = key.group * 10 + key.order;
        index += 1;
    }
    CHECK(index == 4);
    CHECK(seen[0] == 11);
    CHECK(seen[1] == 12);
    CHECK(seen[2] == 21);
    CHECK(seen[3] == 22);
    CHECK(contains(ranked, Ranked{2, 2}));
    destroy(&ranked);

    Hash_Set<int> left;
    Hash_Set<int> right;
    CHECK(try_add(&left, 1));
    CHECK(try_add(&left, 3));
    CHECK(try_add(&right, 3));
    CHECK(try_add(&right, 1));
    CHECK(left == right);
    CHECK(hash(left) == hash(right));
    CHECK(try_add(&right, 4));
    CHECK(left != right);
    destroy(&left);
    destroy(&right);

    Hash_Set<String_View, Case_Insensitive_Hash, Case_Insensitive_Equal> names;
    CHECK(try_add(&names, "Hello"));
    CHECK(contains(names, "HELLO"));
    CHECK(!try_add(&names, "hello"));
    CHECK(names.entries.size == 1);
    CHECK(count(names, "Hello") == 1);
    CHECK(count(names, "HELLO") == 0);
    CHECK(is_valid(names));
    destroy(&names);

    Hash_Set<int, Constant_Hash> collided;
    for (int key = 0; key < 32; key += 1) {
        CHECK(try_add(&collided, key));
    }
    CHECK(is_valid(collided));
    CHECK(!try_add(&collided, 7));
    CHECK(try_remove(&collided, 15));
    CHECK(!contains(collided, 15));
    CHECK(contains(collided, 31));
    CHECK(is_valid(collided));
    destroy(&collided);

    Hash_Set<Label, Id_Hash, Id_Equal> labels;
    CHECK(try_add(&labels, Label{1, 10}));
    CHECK(contains(labels, Label{1, 99}));
    CHECK(!try_add(&labels, Label{1, 4}));
    CHECK(labels.entries.size == 1);
    CHECK(count(labels, Label{1, 10}) == 1);
    CHECK(count(labels, Label{1, 99}) == 0);
    CHECK(find(labels, Label{1, 0})->tag == 10);
    const Label *updated = add(&labels, Label{1, 4});
    CHECK(updated == find(labels, Label{1, 0}));
    CHECK(labels.entries.size == 1 && find(labels, Label{1, 0})->tag == 4);
    CHECK(is_valid(labels));
    destroy(&labels);

    Hash_Set<int> fitted;
    for (int key = 0; key < 20; key += 1) {
        CHECK(try_add(&fitted, key));
    }
    CHECK(fitted.slots.size > HASH_TABLE_MIN_SLOTS);
    for (int key = 0; key < 18; key += 1) {
        CHECK(try_remove(&fitted, key));
    }
    const usize grown_slots = fitted.slots.size;
    CHECK(try_shrink_to_fit(&fitted));
    CHECK(fitted.slots.size < grown_slots);
    CHECK(fitted.slots.size == HASH_TABLE_MIN_SLOTS);
    CHECK(contains(fitted, 18));
    CHECK(contains(fitted, 19));
    CHECK(is_valid(fitted));
    clear(&fitted);
    shrink_to_fit(&fitted);
    CHECK(fitted.entries.data == nullptr);
    CHECK(fitted.slots.data == nullptr);
    CHECK(fitted.entries.capacity == 0);
    CHECK(fitted.slots.capacity == 0);
    CHECK(try_add(&fitted, 6));
    CHECK(contains(fitted, 6));
    destroy(&fitted);

    Hash_Set<s64> wide_keys;
    CHECK(try_add(&wide_keys, s64{7}));
    CHECK(contains(wide_keys, 7));
    CHECK(find(wide_keys, 7) != nullptr && *find(wide_keys, 7) == 7);
    CHECK(count(wide_keys, 7) == 1);
    CHECK(try_remove(&wide_keys, 7));
    CHECK(!contains(wide_keys, 7));
    destroy(&wide_keys);

    Hash_Set<String_View> words;
    CHECK(try_add(&words, "hello"));
    CHECK(contains(words, "hello"));
    CHECK(find(words, "hello") != nullptr);
    CHECK(try_remove(&words, "hello"));
    destroy(&words);

    Arena arena;
    Arena_Options options;
    options.initial_capacity = 4096;
    init(&arena, options);
    Hash_Set<int> from_arena;
    init_with_allocator(&from_arena, to_allocator(&arena));
    CHECK(try_add(&from_arena, 4));
    CHECK(contains(from_arena, 4));
    CHECK(is_valid(from_arena));
    destroy(&from_arena);
    destroy(&arena);

    {
        NOSTD_TEMPORARY_SCOPE();
        NOSTD_PUSH_ALLOCATOR(get_temporary_allocator());
        Hash_Set<int> temporary;
        CHECK(try_add(&temporary, 8));
        CHECK(try_add(&temporary, 3));
        CHECK(contains(temporary, 3));
        CHECK(temporary.slots.size == HASH_TABLE_MIN_SLOTS);
        CHECK(is_valid(temporary.entries.allocator));
        destroy(&temporary);
    }
    destroy_temporary_storage();
}
