#include <nostd/bit_set.hpp>

#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>

#include "check.hpp"

using namespace nostd;

template <typename T>
concept Can_Resize_Bits = requires(T *set) { resize(set, 1); };

static_assert(Can_Resize_Bits<Dynamic_Bit_Set> && !Can_Resize_Bits<Bit_Set<8>>);

static constexpr bool bit_set_works() noexcept {
    Bit_Set<17> set;
    const Bit_Set<17> empty;
    if (set != empty || set[0] || set[16]) return false;

    if (min(set) || max(set) || !contains(set, false) || contains(set, true)) return false;
    if (count(set, false) != 17 || count(set, true) != 0) return false;

    set_bit(&set, 7);
    set_bit(&set, 8);
    set_bit(&set, 16);
    if (!set[7] || !set[8] || !set[16] || set[6] || set[9]) return false;
    if (set == empty || hash(set) == hash(empty)) return false;

    set_bit(&set, 8, false);
    const Bit_Set<17> &view = set;
    usize index             = 0;
    for (bool bit : view) {
        if (bit != (index == 7 || index == 16)) return false;
        index += 1;
    }
    if (index != 17) return false;

    auto iterator = begin(view);
    if (&(iterator += 17) != &iterator || iterator != end(view)) return false;
    if (&(iterator -= 17) != &iterator || iterator != begin(view)) return false;
    iterator -= -17;
    if (iterator != end(view)) return false;
    iterator += -17;
    if (iterator == end(view)) return false;
    const auto previous = iterator++;
    if (previous.index != 0 || iterator.index != 1 || *previous) return false;
    ++iterator;
    if (iterator.index != 2) return false;
    if (&--iterator != &iterator || iterator.index != 1) return false;
    if ((iterator--).index != 1 || iterator != begin(view)) return false;
    iterator++;
    ++iterator;
    const auto advanced = iterator + 5;
    if (advanced.index != 7 || !*advanced || iterator.index != 2) return false;
    if ((end(view) - 1).index != 16 || !*(end(view) - 1)) return false;
    if ((begin(view) + 17) != end(view) || (end(view) - 17) != begin(view)) return false;

    auto with_padding = set;
    with_padding.bytes[2] |= 0xFEu;
    if (with_padding != set || Default_Hash{}(with_padding) != hash(set)) return false;

    if (min(with_padding) || !max(with_padding) || count(with_padding, true) != 2) return false;
    if (max(Bit_Set<9>{{0, 0xFEu}}) || !min(Bit_Set<9>{{0xFFu, 1}})) return false;
    set_bit(&with_padding, 16, false);
    if (with_padding == set || hash(with_padding) == hash(set)) return false;

    clear(&with_padding);
    return with_padding == empty && with_padding.bytes[2] == 0 && hash(with_padding) == hash(empty);
}

static_assert(Is_Trivial_Value<Dynamic_Bit_Set>);
static_assert(Is_Hashable<Dynamic_Bit_Set>);
static_assert(Is_Trivial_Value<Bit_Set<17>>);
static_assert(Is_Hashable<Bit_Set<17>>);
static_assert(sizeof(Bit_Set<17>) == 3);
static_assert(Bit_Set<17>{}.size == 17 && Bit_Set<17>{}.capacity == 17);
static_assert(Bit_Set<8>{{0x80u}}[7]);
static_assert(Bit_Set<8>{{0x80u}} != Bit_Set<8>{});
static_assert(hash(Bit_Set<8>{{0x80u}}) != hash(Bit_Set<8>{}));
static_assert(hash(Bit_Set<1>{}) != hash(Bit_Set<8>{}));
static_assert(bit_set_works());

static constexpr bool dynamic_bits_work() noexcept {
    Dynamic_Bit_Set limited;
    if (try_append(&limited, true) || limited.size != 0) return false;
    reserve(&limited, 8);
    for (usize index = 0; index < 8; index += 1) {
        if (!try_append(&limited, index == 3)) return false;
    }
    if (try_append(&limited, true) || limited.size != 8 || !limited[3]) return false;
    destroy(&limited);

    Dynamic_Bit_Set bits;
    init(&bits, 9);
    if (!try_reserve(&bits, 100)) return false;
    if (get_capacity(bits) < 100 || bits.size != 9) return false;
    if (!try_shrink_to_fit(&bits) || get_capacity(bits) != 16) return false;
    auto iterator = begin(bits);
    if (&(iterator += 9) != &iterator || iterator != end(bits)) return false;
    if (&(iterator -= 9) != &iterator || iterator != begin(bits)) return false;
    iterator -= -9;
    if (iterator != end(bits)) return false;
    iterator += -9;
    if (iterator == end(bits) || (end(bits) - 1).index != 8) return false;
    const auto previous = iterator++;
    if (previous.index != 0 || iterator.index != 1 || (begin(bits) + 9) != end(bits)) return false;
    if (&--iterator != &iterator || iterator != begin(bits)) return false;
    iterator = end(bits);
    if (iterator-- != end(bits) || iterator.index != 8) return false;
    if (&++iterator != &iterator || iterator != end(bits)) return false;
    iterator--;
    iterator++;
    if (iterator != end(bits) || end(bits) + (-9) != begin(bits)) return false;

    set_bit(&bits, 8);
    set_bit(&bits, 1);
    resize(&bits, 5);
    resize(&bits, 8);
    append(&bits, false);
    if (bits[8] || count_set_bits(bits) != 1 || !*(end(bits) - 8)) return false;
    Bit_Set<9> fixed;
    set_bit(&fixed, 1);
    bits.bytes[1] |= 0xFEu;
    if (bits != fixed || hash(bits) != hash(fixed) || is_sorted(bits)) return false;

    if (min(bits) || !max(bits) || count(bits, false) != 8 || count(bits, true) != 1) return false;
    sort(&bits);
    sort(&fixed);
    if (!is_sorted(bits) || !bits[8] || bits != fixed) return false;
    constexpr auto descending = [](bool a, bool b) { return a > b; };
    stable_sort(&bits, descending);
    if (!is_sorted(bits, descending) || !bits[0]) return false;
    reset(&bits);
    if (bits.size != 9 || count_set_bits(bits) != 0) return false;
    set_bit(&bits, 2);
    if (!try_remove(&bits, 1) || bits.size != 8 || !bits[1] || count_set_bits(bits) != 1) return false;
    if (try_remove(&bits, bits.size) || bits.size != 8) return false;
    remove(&bits, 1);
    if (bits.size != 7 || count_set_bits(bits) != 0) return false;
    if (!try_append(&bits, true) || bits.size != 8 || !bits[7]) return false;
    remove(&bits, 7);
    if (bits.size != 7 || count_set_bits(bits) != 0) return false;
    resize(&bits, 0);
    if (bits != Dynamic_Bit_Set{} || hash(bits) != hash(Dynamic_Bit_Set{})) return false;

    if (contains(bits, false) || contains(bits, true) || count(bits, false) != 0 || count(bits, true) != 0) return false;
    destroy(&bits);
    return is_empty(bits);
}

static_assert(dynamic_bits_work());

static constexpr bool bit_set_batches() noexcept {
    Dynamic_Bit_Set bits;
    constexpr bool input[] = {true, false, true, false, true};
    if (try_append(&bits, input)) return false;
    reserve(&bits, 8);
    if (!try_append(&bits, input) || try_append(&bits, input) || bits.size != 5) return false;
    append(&bits, input);
    if (bits.size != 10 || try_remove(&bits, 8, 3)) return false;
    remove(&bits, 1, 6);
    if (bits.size != 4 || !bits[0] || !bits[1] || bits[2] || !bits[3]) return false;
    destroy(&bits);
    return true;
}

static_assert(bit_set_batches());

void test_bit_set() {
    CHECK(bit_set_batches());
    CHECK(bit_set_works());
    CHECK(dynamic_bits_work());
    Bit_Set<9> fixed;
    fill(&fixed, true);
    CHECK(count_set_bits(fixed) == 9 && fixed.bytes[1] == 1);
    Dynamic_Bit_Set bits;
    init(&bits, 9);
    fill(&bits, true);
    CHECK(count_set_bits(bits) == 9 && bits.bytes[1] == 1);
    reset(&bits);
    CHECK(bits.size == 9 && count_set_bits(bits) == 0);
    clear(&bits);
    CHECK(bits.size == 0 && bits.bytes.size == 0);
    CHECK(to_string_view(format<8>("%", bits)) == "[]");
    append(&bits, true);
    append(&bits, false);
    CHECK(to_string_view(format<32>("%", bits)) == "[true, false]");
    for (usize size = 0; size <= 65; size += 1) {
        resize(&bits, size);
        for (usize index = 0; index < size; index += 1) {
            set_bit(&bits, index, index % 3 == 0);
        }
        sort(&bits);
        CHECK(count_set_bits(bits) == (size + 2) / 3);
        CHECK(is_sorted(bits));
    }
    destroy(&bits);
}
