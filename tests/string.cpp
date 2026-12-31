#include <nostd/string.hpp>

#include <nostd/types.hpp>
#include <nostd/array.hpp>
#include <nostd/compiler.hpp>
#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/slice.hpp>
#include <nostd/sort.hpp>
#include <nostd/string_view.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/arena.hpp>
#include <nostd/mem/bump.hpp>
#include <nostd/mem/temporary_storage.hpp>

#include "check.hpp"

using namespace nostd;

consteval bool comptime_static_string() noexcept {
    Static_String<8> fixed;
    if (!try_append(&fixed, "hi")) return false;

    if (&min(fixed) != fixed.data || &max(fixed) != fixed.data + 1) return false;
    if (!contains(fixed, 'h') || !contains(fixed, "hi") || contains(fixed, "ih")) return false;
    const Find_Index match = find_index(fixed, 'i');
    if (!match.found || match.index != 1 || !find_index(fixed, "hi").found) return false;
    if (try_get(&fixed, 0) == nullptr || *try_get(&fixed, 0) != 'h' || try_get(fixed, fixed.size) != nullptr) return false;
    append(&fixed, fixed);
    if (!(fixed == "hihi")) return false;
    insert(&fixed, 1, "c");
    if (!(fixed == "hcihi")) return false;
    clear(&fixed);
    append(&fixed, "hihi");
    insert(&fixed, 1, fixed);
    if (!(fixed == "hhihiihi") || fixed.data[fixed.size] != '\0') return false;

    clear(&fixed);
    append(&fixed, "ab");
    if (!try_append(&fixed, create_string_view(fixed.data + 1, 2))) return false;
    if (fixed.size != 4 || fixed.data[0] != 'a' || fixed.data[1] != 'b' || fixed.data[2] != 'b' || fixed.data[3] != '\0') {
        return false;
    }

    clear(&fixed);
    append(&fixed, "aaa");
    if (replace_all(&fixed, "aa", "XYZ") != 1 || !(fixed == "XYZa")) return false;
    clear(&fixed);
    append(&fixed, "aba");
    if (replace_all(&fixed, "a", "A") != 2 || !(fixed == "AbA")) return false;
    if (format_append(&fixed, "=%", 3) != Format_Error::NONE || !(fixed == "AbA=3")) return false;
    return true;
}

#if NOSTD_HAS_CONSTEXPR_ALLOCATION
consteval bool comptime_string() noexcept {
    String text;
    append(&text, "hello");
    if (!(text == "hello") || text.data[text.size] != '\0') return false;
    if (try_get(&text, 0) == nullptr || *try_get(&text, 0) != 'h' || try_get(text, text.size) != nullptr) return false;
    append(&text, '!');
    if (!(text == "hello!")) return false;
    append(&text, text);
    if (!(text == "hello!hello!") || text.data[text.size] != '\0') return false;
    insert(&text, 5, "??");
    if (!begins_with(to_string_view(text), "hello??")) return false;
    remove(&text, 5, 2);
    truncate(&text, 5);
    if (!(text == "hello") || text.data[text.size] != '\0') return false;
    shrink_to_fit(&text);
    if (text.capacity != 5 || !(text == "hello") || text.data[text.size] != '\0') return false;
    if (replace_all(&text, "l", "L") != 2 || !(text == "heLLo")) return false;
    if (replace_all(&text, text, "x") != 1 || !(text == "x")) return false;
    clear(&text);
    append_code_point(&text, 0xE9u);
    if (text.size != 2) return false;
    if (static_cast<u8>(text.data[0]) != 0xC3u || static_cast<u8>(text.data[1]) != 0xA9u) return false;
    destroy(&text);

    String copied = create_string("copied");
    if (!(copied == "copied")) return false;
    destroy(&copied);

    String_View parts[] = {"a", "b", "c"};
    String joined       = join(parts, String_View{", "});
    const bool joined_ok = joined == "a, b, c" && joined.data[joined.size] == '\0';
    destroy(&joined);
    if (!joined_ok) return false;

    Static_String<8> aliased;
    append(&aliased, "aba");
    if (replace_all(&aliased, aliased, "x") != 1 || !(aliased == "x")) return false;
    return true;
}
#endif

namespace {

bool accepts_view(String_View view) {
    return view == "hello";
}

} // namespace

static_assert(Is_Trivial_Value<String>);
static_assert(Is_Trivial_Value<Static_String<6>>);

static constexpr bool string_assignment() noexcept {
    String text = "text";
    if (text != "text" || text.data[4] != '\0') return false;
    text = "longer string";
    if (text != "longer string" || text.data[text.size] != '\0') return false;
    char *data = text.data;
    text = text.data + 7;
    if (text != "string" || text.data != data || text.data[6] != '\0') return false;
    text = create_string_view(text.data, 3);
    if (text != "str" || text.data[3] != '\0') return false;
    text = "";
    if (text.size != 0 || text.data != data || text.data[0] != '\0') return false;
    destroy(&text);

    Static_String<6> fixed = "text";
    if (fixed != "text") return false;
    fixed = "string";
    if (fixed != "string" || fixed.data[6] != '\0') return false;
    fixed = fixed.data + 3;
    if (fixed != "ing" || fixed.data[3] != '\0') return false;
    fixed = "";
    if (fixed.size != 0 || fixed.data[0] != '\0') return false;

    Static_String16<3> wide = u"a\0b";
    return wide.size == 3 && wide == u"a\0b" && wide.data[3] == 0;
}

static_assert(string_assignment());

static constexpr bool string_batches() noexcept {
    Static_String<4> fixed;
    if (!try_insert(&fixed, 0, "abcd") || try_insert(&fixed, 2, "e")) return false;
    if (!try_remove(&fixed, 1, 2) || fixed != "ad") return false;
    String text;
    reserve(&text, 6);
    if (!try_append(&text, "abc") || !try_insert(&text, 1, text) || text != "aabcbc") return false;
    if (try_append(&text, "x") || try_remove(&text, 2, USIZE_MAX) || text.data[6] != 0) return false;
    if (!try_remove(&text, 1, 3) || text != "abc" || text.data[3] != 0) return false;
    destroy(&text);
    return true;
}

static_assert(string_batches());

void test_string() {
    CHECK(string_assignment());
    CHECK(string_batches());
    CHECK(comptime_static_string());
#if NOSTD_HAS_CONSTEXPR_ALLOCATION
    CHECK(comptime_string());
#endif
    String text;
    append(&text, "hello");
    CHECK(text.size == 5);
    CHECK(text.capacity == STRING_MIN_CAPACITY);
    CHECK(text.data[text.size] == '\0');
    CHECK(is_valid(text.allocator));
    CHECK(text == "hello");
    CHECK(count(text, 'l') == 2);
    CHECK(count(text, 'z') == 0);

    CHECK(min(text) == 'e' && max(text) == 'o');
    CHECK(contains(text, 'e') && contains(text, "ll") && !contains(text, "elx"));
    const Find_Index last_l = find_index(text, 'l', 3);
    const Find_Index suffix = find_index(text, "lo");
    CHECK(last_l.found && last_l.index == 3 && suffix.found && suffix.index == 3);
    CHECK(!find_index(text, "lo", 4).found);
    CHECK(!contains(String{}, 'x') && contains(String{}, ""));

    String overlap = create_string("aaaaa");
    CHECK(replace_all(&overlap, "aa", "WXYZ") == 2);
    CHECK(overlap == "WXYZWXYZa" && overlap.data[9] == '\0');
    destroy(&overlap);

    String same = create_string("hello");
    CHECK(text == same);
    destroy(&same);
    CHECK(accepts_view(text));
    String_View view = text;
    CHECK(view == "hello");
    CHECK(begins_with(to_string_view(text), "hel"));
    CHECK(find_index(to_string_view(text), "ll").found);

    append(&text, '!');
    CHECK(text == "hello!");
    CHECK(text.data[text.size] == '\0');
    append(&text, text);
    CHECK(text == "hello!hello!");
    CHECK(text.data[text.size] == '\0');

    insert(&text, 5, "??");
    CHECK(begins_with(to_string_view(text), "hello??"));
    remove(&text, 5, 2);
    CHECK(begins_with(to_string_view(text), "hello!"));
    truncate(&text, 5);
    CHECK(text == "hello");
    CHECK(text.data[text.size] == '\0');

    CHECK(replace_all(&text, "l", "L") == 2);
    CHECK(text == "heLLo");
    CHECK(replace_all(&text, "LL", "ll") == 1);
    CHECK(text == "hello");
    CHECK(replace_all(&text, "h", "hh") == 1);
    CHECK(text == "hhello");
    CHECK(replace_all(&text, "z", "qq") == 0);
    CHECK(text == "hhello");
    CHECK(replace_all(&text, "ll", "") == 1);
    CHECK(text == "hheo");
    clear(&text);
    append(&text, "aaa");
    CHECK(replace_all(&text, "a", "bb") == 3);
    CHECK(text == "bbbbbb");
    CHECK(text.data[text.size] == '\0');
    CHECK(replace_all(&text, text, "x") == 1);
    CHECK(text == "x");

    clear(&text);
    append_code_point(&text, 0xE9u);
    CHECK(text.size == 2);
    CHECK(static_cast<u8>(text.data[0]) == 0xC3u);
    CHECK(static_cast<u8>(text.data[1]) == 0xA9u);
    CHECK(text.data[text.size] == '\0');

    String_View parts[] = {"a", "b", "c"};
    String joined = join(parts, String_View{", "});
    CHECK(joined == "a, b, c");
    CHECK(joined.data[joined.size] == '\0');
    destroy(&joined);

    String formatted = format_string(get_allocator(), "value %", 42);
    CHECK(formatted == "value 42");
    CHECK(formatted.data[formatted.size] == '\0');
    CHECK(format_append(&formatted, "!") == Format_Error::NONE);
    CHECK(formatted == "value 42!");
    destroy(&formatted);

    String again = create_string("copied");
    CHECK(again == "copied");
    destroy(&again);
    destroy(&text);

    String reserved;
    init(&reserved, 32);
    CHECK(reserved.size == 0 && reserved.capacity >= 32);
    CHECK(reserved.data[0] == '\0');
    destroy(&reserved);

    Arena arena;
    Arena_Options options;
    options.initial_capacity = 4096;
    init(&arena, options);
    String on_arena;
    on_arena.allocator = to_allocator(&arena);
    init(&on_arena, 4, get_temporary_allocator());
    CHECK(get_used_bytes(arena) > 0);
    on_arena = "abcd";
    on_arena = "abcdef";
    CHECK(on_arena.allocator.data == &arena);
    CHECK(on_arena == "abcdef");
    CHECK(on_arena.data[on_arena.size] == '\0');
    destroy(&on_arena);

    on_arena.allocator = to_allocator(&arena);
    on_arena = "text";
    CHECK(on_arena.allocator.data == &arena && on_arena == "text");
    destroy(&on_arena);
    destroy(&arena);

    Arena fixed;
    Arena_Options fixed_options;
    fixed_options.initial_capacity = 64;
    fixed_options.max_capacity     = 64;
    fixed_options.growth           = Arena_Growth::FIXED;
    init(&fixed, fixed_options);
    String tight;
    init_with_allocator(&tight, to_allocator(&fixed));
    CHECK(try_reserve(&tight, 4));
    char *kept = tight.data;
    CHECK(kept != nullptr && kept[0] == '\0');
    CHECK(!try_reserve(&tight, 128));
    CHECK(tight.data == kept);
    CHECK(tight.capacity == 4);
    destroy(&tight);
    destroy(&fixed);

    String fitted = create_string("hello");
    reserve(&fitted, 32);
    CHECK(fitted.capacity >= 32);
    truncate(&fitted, 2);
    shrink_to_fit(&fitted);
    CHECK(fitted.capacity == 2);
    CHECK(fitted == "he");
    CHECK(fitted.data[fitted.size] == '\0');
    char *fitted_data = fitted.data;
    shrink_to_fit(&fitted);
    CHECK(fitted.data == fitted_data);
    clear(&fitted);
    shrink_to_fit(&fitted);
    CHECK(fitted.data == nullptr);
    CHECK(fitted.capacity == 0);
    append(&fitted, "z");
    CHECK(fitted == "z");
    CHECK(fitted.data[fitted.size] == '\0');
    destroy(&fitted);

    u8 append_storage[64] = {};
    Bump append_bump;
    init(&append_bump, append_storage, sizeof(append_storage));
    String repeated;
    init(&repeated, 8, to_allocator(&append_bump));
    append(&repeated, "abcd");
    append(&repeated, repeated);
    CHECK(get_used_bytes(append_bump) == 9);
    append(&repeated, create_string_view(repeated.data + 2, 4));
    CHECK(repeated == "abcdabcdcdab");
    CHECK(get_used_bytes(append_bump) == repeated.capacity + 1);
    destroy(&repeated);

    alignas(char) u8 blocked_storage[8] = {};
    Bump blocked_bump;
    init(&blocked_bump, blocked_storage, sizeof(blocked_storage));
    String blocked;
    init_with_allocator(&blocked, to_allocator(&blocked_bump));
    CHECK(try_reserve(&blocked, 4));
    append(&blocked, "ab");
    CHECK(allocate_array<char>(to_allocator(&blocked_bump), 3) != nullptr);
    char *blocked_data = blocked.data;
    CHECK(!try_shrink_to_fit(&blocked));
    CHECK(blocked.data == blocked_data);
    CHECK(blocked.capacity == 4);
    CHECK(blocked == "ab");
    CHECK(blocked.data[blocked.size] == '\0');
    destroy(&blocked);

    {
        NOSTD_TEMPORARY_SCOPE();
        String scratch = format_string(get_temporary_allocator(), "n=%", 7);
        CHECK(scratch == "n=7");
        destroy(&scratch);
    }
    destroy_temporary_storage();

    Static_String<4> fixed_text;
    CHECK(is_empty(fixed_text));
    CHECK(try_append(&fixed_text, "hi"));
    CHECK(fixed_text == "hi");
    CHECK(fixed_text.data[fixed_text.size] == '\0');
    CHECK(try_append(&fixed_text, '!'));
    CHECK(!try_append(&fixed_text, "yz"));
    CHECK(fixed_text.size == 3);
    CHECK(fixed_text == "hi!");
    CHECK(count(fixed_text, 'i') == 1);
    CHECK(is_full(fixed_text) == false);
    CHECK(try_append(&fixed_text, '?'));
    CHECK(is_full(fixed_text));
    CHECK(!try_append(&fixed_text, 'x'));
    CHECK(fixed_text.data[fixed_text.size] == '\0');

    String_View fixed_view = fixed_text;
    CHECK(fixed_view == "hi!?");
    CHECK(accepts_view(Static_String<5>{}) == false);
    clear(&fixed_text);
    append(&fixed_text, "ab");
    CHECK(replace_all(&fixed_text, "a", "A") == 1);
    CHECK(fixed_text == "Ab");
    insert(&fixed_text, 1, "c");
    CHECK(fixed_text == "Acb");
    remove(&fixed_text, 1, 1);
    CHECK(fixed_text == "Ab");
    truncate(&fixed_text, 1);
    CHECK(fixed_text == "A");
    CHECK(fixed_text.data[1] == '\0');

    Static_String<8> wide;
    CHECK(format_append(&wide, "n=%", 3) == Format_Error::NONE);
    CHECK(wide == "n=3");
    CHECK(format_append(&wide, " too long for this buffer") == Format_Error::TRUNCATED);
    CHECK(wide.size == 8);
    CHECK(wide.data[wide.size] == '\0');

    Array<String_View> pieces = split("a,,b", ',');
    CHECK(pieces.size == 3);
    CHECK(pieces[0] == "a" && is_empty(pieces[1]) && pieces[2] == "b");
    destroy(&pieces);

    Array<String_View> words = split(String_View{"Apple and Banana and Cake"}, " and ");
    CHECK(words.size == 3);
    CHECK(words[0] == "Apple" && words[1] == "Banana" && words[2] == "Cake");
    destroy(&words);

    Array<String_View> empty_split = split({}, ',');
    CHECK(empty_split.size == 1 && is_empty(empty_split[0]));
    destroy(&empty_split);

    Static_String<8> sorted;
    append(&sorted, "cba");
    String owned = create_string(sorted);
    CHECK(!is_sorted(sorted) && !is_sorted(owned));
    CHECK(hash(sorted) == hash("cba") && hash(owned) == hash(sorted));
    sort(&sorted);
    stable_sort(&owned);
    CHECK(is_sorted(sorted) && is_sorted(owned));
    CHECK(to_string_view(format<16>("%/%", sorted, owned)) == "abc/abc");
    CHECK(hash(sorted) == hash("abc") && hash(owned) == hash(sorted));

    constexpr auto descending = [](char left, char right) { return left > right; };
    stable_sort(&sorted, descending);
    sort(&owned, descending);
    CHECK(is_sorted(sorted, descending) && is_sorted(owned, descending));
    CHECK(sorted == "cba" && owned == "cba");
    CHECK(sorted.data[sorted.size] == '\0' && owned.data[owned.size] == '\0');
    fill(&owned, 'x');
    CHECK(owned.size == 3 && owned.data[0] == 'x' && owned.data[2] == 'x' && owned.data[3] == '\0');
    destroy(&owned);

    String endings = create_string("a\r\nb\rc\n");
    normalize_line_endings(&endings);
    CHECK(endings == "a\nb\nc\n");
    destroy(&endings);

    Static_String<16> static_endings;
    append(&static_endings, "a\r\nb\r");
    normalize_line_endings(&static_endings);
    CHECK(static_endings == "a\nb\n");
    CHECK(static_endings.data[static_endings.size] == '\0');
}
