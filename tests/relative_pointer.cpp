#include <nostd/relative_pointer.hpp>

#include <nostd/format.hpp>
#include <nostd/hash.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>

#include "check.hpp"

using namespace nostd;

void test_relative_pointer() {
    struct Record {
        int before = 1;
        Relative_Pointer<int> link;
        int after  = 2;
    };

    Record record;
    CHECK(decode(&record.link) == nullptr);
    CHECK(to_string_view(format<16>("%", record.link)) == "null");
    CHECK(encode(&record.link, &record.after));
    CHECK(get_offset(record.link) == 4);
    CHECK(to_string_view(format<16>("%", record.link)) == "4");
    Record copy = record;
    CHECK(copy.link == record.link && hash(copy.link) == hash(record.link));
    CHECK(decode(&copy.link) == &copy.after);
    const auto *start = reinterpret_cast<const u8 *>(&copy);
    CHECK(decode(&copy.link, {start, sizeof(copy)}) == &copy.after);
    CHECK(decode(&copy.link, {start, sizeof(copy) - 1}) == nullptr);
    CHECK(decode(&copy.link, start + 1) == nullptr);
    CHECK(encode(&copy.link, &copy.before));
    CHECK(get_offset(copy.link) == -4 && decode(&copy.link) == &copy.before);
    CHECK(encode(&copy.link, &copy.before, &copy.before));
    CHECK(!is_null(copy.link) && decode(&copy.link, &copy.before) == &copy.before);
    CHECK(encode(&copy.link, nullptr) && is_null(copy.link));

    u8 data[257] = {};
    Relative_Pointer<u8, s8> small;
    CHECK(encode(&small, data + 255, data + 128));
    CHECK(!encode(&small, data + 256, data + 128));
    CHECK(decode(&small, data + 128) == data + 255);
    CHECK(encode(&small, data + 1, data + 128));
    CHECK(!encode(&small, data, data + 128));
    CHECK(decode(&small, data + 128) == data + 1);
    Relative_Pointer<const u8, s64> wide;
    CHECK(encode(&wide, data + 256, data));
    CHECK(decode(&wide, data) == data + 256);
}
