#include <nostd/filesystem.hpp>

#include <nostd/sleep.hpp>
#include <nostd/time.hpp>
#include <nostd/types.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/mem/temporary_storage.hpp>

#include "check.hpp"

using namespace nostd;

static_assert(is_path_separator('/'));
static_assert(is_path_separator('\\'));
static_assert(!is_path_separator('a'));

static_assert(is_absolute_path("/a"));
static_assert(is_absolute_path("\\a"));
static_assert(is_absolute_path("C:/a"));
static_assert(is_absolute_path("C:\\a"));
static_assert(is_absolute_path("//server/share"));
static_assert(!is_absolute_path("C:a"));
static_assert(!is_absolute_path("file"));
static_assert(!is_absolute_path(""));

static_assert(get_file_name("a/b/c.txt") == "c.txt");
static_assert(get_file_name("a\\b\\c.txt") == "c.txt");
static_assert(get_file_name("a/b/") == "b");
static_assert(is_empty(get_file_name("/")));
static_assert(get_stem("a/b/c.txt") == "c");
static_assert(get_stem(".bashrc") == ".bashrc");
static_assert(get_stem("a.tar.gz") == "a.tar");
static_assert(get_extension("a/b/c.txt") == "txt");
static_assert(is_empty(get_extension(".bashrc")));
static_assert(get_extension("a.tar.gz") == "gz");
static_assert(get_parent("a/b/c") == "a/b");
static_assert(get_parent("/") == "/");
static_assert(get_parent("C:/foo") == "C:/");
static_assert(get_parent("//server/share/a") == "//server/share");
static_assert(is_empty(get_parent("file")));

constexpr bool normalized_is(const char *input, const char *expected) noexcept {
    String path = create_string(input);
    normalize_path(&path);
    const bool same = path == expected;
    destroy(&path);
    return same;
}

static_assert(normalized_is("a\\b\\..\\c\\", "a/c"));
static_assert(normalized_is("/a/../b", "/b"));
static_assert(normalized_is("/../b", "/b"));
static_assert(normalized_is("a/../../b", "../b"));
static_assert(normalized_is("a//b/./c/", "a/b/c"));
static_assert(normalized_is("//server/share/a/../b", "//server/share/b"));
static_assert(normalized_is("C:/foo/../bar", "C:/bar"));
static_assert(normalized_is("C:foo/../bar", "C:bar"));
static_assert(normalized_is(".", ""));

static_assert(to_string_view(File_Error::NOT_FOUND) == "not found");

namespace {

void destroy_strings(Array<String> *paths) noexcept {
    for (usize index = 0; index < paths->size; index += 1) {
        destroy(&paths->data[index]);
    }
    destroy(paths);
}

struct Visit_Count {
    int files      = 0;
    int directories = 0;
    int skipped_hit = 0;
    bool saw_deep  = false;
    bool saw_b     = false;
};

Visit_Result count_visit(const Directory_Entry &entry, void *user) noexcept {
    auto *count = static_cast<Visit_Count *>(user);
    if (entry.type == File_Type::DIRECTORY) count->directories += 1;
    else count->files += 1;
    if (entry.name == "deep.txt") count->saw_deep = true;
    if (entry.name == "b") count->saw_b = true;
    return Visit_Result::CONTINUE;
}

Visit_Result stop_visit(const Directory_Entry &, void *user) noexcept {
    int *seen = static_cast<int *>(user);
    *seen += 1;
    return Visit_Result::STOP;
}

Visit_Result skip_visit(const Directory_Entry &entry, void *user) noexcept {
    auto *count = static_cast<Visit_Count *>(user);
    if (entry.type == File_Type::DIRECTORY && entry.name == "a") {
        count->skipped_hit += 1;
        return Visit_Result::SKIP;
    }
    if (entry.name == "deep.txt") count->saw_deep = true;
    if (entry.name == "b") count->saw_b = true;
    return Visit_Result::CONTINUE;
}

struct Watch_Events {
    bool added       = false;
    bool modified    = false;
    bool moved_from  = false;
    bool moved_to    = false;
    bool removed     = false;
    bool new_folder  = false;
    bool nested_file = false;
};

void record_change(const File_Change &change, void *user) noexcept {
    auto *events = static_cast<Watch_Events *>(user);
    CHECK(is_absolute_path(change.path));
    const String_View name = get_file_name(change.path);
    using enum File_Change_Event;
    if (name == "тест.txt") {
        if (change.event == ADDED) events->added = true;
        if (change.event == MODIFIED) events->modified = true;
        if (change.event == MOVED_FROM || change.event == REMOVED) events->moved_from = true;
    }
    if (name == "renamed.txt") {
        if (change.event == MOVED_TO || change.event == ADDED) events->moved_to = true;
        if (change.event == REMOVED) events->removed = true;
    }
    if (name == "new_folder" && change.event == ADDED) events->new_folder = true;
    if (name == "nested.txt" && change.event == ADDED) events->nested_file = true;
}

bool wait_for_change(File_Watcher *watcher, Watch_Events *events, bool Watch_Events::*field) noexcept {
    const auto deadline = now_monotonic() + milliseconds(2000);
    while (!(events->*field)) {
        if (process_changes(watcher, record_change, events) != File_Error::NONE) return false;
        if (events->*field) return true;
        if (now_monotonic() >= deadline) return false;
        sleep_for(milliseconds(1));
    }
    return true;
}

void check_watcher(String_View root) {
    NOSTD_TEMPORARY_SCOPE();
    File_Watcher watcher;
    File_Watcher shallow;
    init(&watcher);
    init(&shallow, TEMPORARY_ALLOCATOR);
    CHECK(add_directory(&watcher, "") == File_Error::INVALID_PATH);
    CHECK(add_directory(&watcher, "nostd_test_files/missing") == File_Error::NOT_FOUND);
    CHECK(add_directory(&watcher, root) == File_Error::NONE);
    CHECK(add_directory(&watcher, root) == File_Error::ALREADY_EXISTS);
    CHECK(add_directory(&shallow, root, false) == File_Error::NONE);
    CHECK(add_directory(&shallow, "nostd_test_files/a", false) == File_Error::NONE);

    Watch_Events events;
    CHECK(process_changes(&watcher, record_change, &events) == File_Error::NONE);
    const String_View path  = "nostd_test_files/a/b/тест.txt";
    const String_View moved = "nostd_test_files/a/b/renamed.txt";
    CHECK(write_entire_file(path, "first") == File_Error::NONE);
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::added));
    CHECK(add_directory(&watcher, path) == File_Error::NOT_A_DIRECTORY);
    events.modified = false;
    CHECK(write_entire_file(path, "second") == File_Error::NONE);
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::modified));
    CHECK(move_path(path, moved) == File_Error::NONE);
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::moved_from));
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::moved_to));
    CHECK(delete_file(moved) == File_Error::NONE);
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::removed));

    Watch_Events direct;
    CHECK(make_directory("nostd_test_files/new_folder") == File_Error::NONE);
    CHECK(wait_for_change(&shallow, &direct, &Watch_Events::new_folder));
    CHECK(!direct.added && !direct.modified && !direct.moved_to && !direct.removed);
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::new_folder));
    CHECK(write_entire_file("nostd_test_files/new_folder/nested.txt", "a") == File_Error::NONE);
    CHECK(wait_for_change(&watcher, &events, &Watch_Events::nested_file));
    destroy(&watcher);
    destroy(&shallow);
    CHECK(delete_directory_recursive("nostd_test_files/new_folder") == File_Error::NONE);
}

} // namespace

void test_filesystem() {
    String joined = join_paths("a", "b");
    CHECK(joined == "a/b");
    append_path(&joined, "/abs");
    CHECK(joined == "/abs");
    destroy(&joined);

    String cwd;
    CHECK(get_working_directory(&cwd) == File_Error::NONE);
    CHECK(is_absolute_path(cwd));

    const String_View root = "nostd_test_files";
    const File_Error removed = delete_directory_recursive(root);
    (void)removed;
    CHECK(make_directory(root) == File_Error::NONE);
    CHECK(make_directory(root) == File_Error::NONE);
    CHECK(make_directory_recursive("nostd_test_files/a/b") == File_Error::NONE);
    CHECK(is_directory("nostd_test_files/a/b"));
    check_watcher(root);

    String hello = join_paths(root, "hello.txt");
    const u8 greeting[] = {'h', 'e', 'l', 'l', 'o'};
    CHECK(write_entire_file(hello, greeting) == File_Error::NONE);

    String loaded;
    CHECK(read_entire_file(hello, &loaded) == File_Error::NONE);
    CHECK(loaded == "hello");
    destroy(&loaded);

    File file;
    CHECK(open(&file, hello, File_Mode::READ) == File_Error::NONE);
    CHECK(is_open(file));
    const native::File_Handle native_handle = get_native_handle(file);
    const File adopted                      = create_file_from_native(native_handle);
    CHECK(is_open(adopted));
    CHECK(get_native_handle(adopted) == native_handle);
    u8 buffer[8]   = {};
    usize got      = 0;
    CHECK(read(&file, buffer, &got) == File_Error::NONE);
    CHECK(got == 5 && buffer[0] == 'h' && buffer[4] == 'o');
    CHECK(read(&file, {buffer, 1}, &got) == File_Error::NONE);
    CHECK(got == 0);
    u64 position = 0;
    CHECK(get_position(file, &position) == File_Error::NONE);
    CHECK(position == 5);
    CHECK(seek(&file, 0, Seek_Origin::START) == File_Error::NONE);
    CHECK(seek(&file, -1, Seek_Origin::END) == File_Error::NONE);
    CHECK(get_position(file, &position) == File_Error::NONE);
    CHECK(position == 4);
    CHECK(read_entire_file(&file, &loaded) == File_Error::NONE);
    CHECK(loaded == "o" && loaded.capacity == 1);
    destroy(&loaded);
    CHECK(read_entire_file(&file, &loaded) == File_Error::NONE);
    CHECK(loaded.size == 0 && loaded.capacity == 0);
    destroy(&loaded);
    constexpr s64 LARGE_OFFSET = 3ll * 1024 * 1024 * 1024;
    CHECK(seek(&file, LARGE_OFFSET, Seek_Origin::START) == File_Error::NONE);
    CHECK(get_position(file, &position) == File_Error::NONE);
    CHECK(position == static_cast<u64>(LARGE_OFFSET));
    CHECK(read_entire_file(&file, &loaded) == File_Error::NONE);
    CHECK(loaded.size == 0 && loaded.capacity == 0);
    destroy(&loaded);
    u64 size = 0;
    CHECK(get_size(file, &size) == File_Error::NONE);
    CHECK(size == 5);
    close(&file);
    CHECK(!is_open(file));

    CHECK(open(&file, "nostd_test_files/missing.txt", File_Mode::READ) == File_Error::NOT_FOUND);
    CHECK(!is_open(file));

    String exclusive_path = join_paths(root, "exclusive.txt");
    CHECK(open(&file, exclusive_path, File_Mode::CREATE_EXCLUSIVE) == File_Error::NONE);
    CHECK(write(&file, "original", 8) == File_Error::NONE);
    File collision;
    CHECK(open(&collision, exclusive_path, File_Mode::CREATE_EXCLUSIVE) == File_Error::ALREADY_EXISTS);
    CHECK(!is_open(collision));
    close(&file);
    CHECK(open(&file, exclusive_path, File_Mode::CREATE_EXCLUSIVE) == File_Error::ALREADY_EXISTS);
    CHECK(!is_open(file));
    CHECK(read_entire_file(exclusive_path, &loaded) == File_Error::NONE);
    CHECK(loaded == "original");
    destroy(&loaded);
    CHECK(open(&file, root, File_Mode::CREATE_EXCLUSIVE) == File_Error::ALREADY_EXISTS);
    CHECK(!is_open(file));
    CHECK(open(&file, "nostd_test_files/missing/exclusive.txt", File_Mode::CREATE_EXCLUSIVE) == File_Error::NOT_FOUND);
    CHECK(!is_open(file));

    CHECK(open(&file, hello, File_Mode::WRITE) == File_Error::NONE);
    CHECK(write(&file, "XYZ", 3) == File_Error::NONE);
    CHECK(sync_to_disk(&file) == File_Error::NONE);
    close(&file);

    CHECK(append_to_file(hello, "YZ") == File_Error::NONE);
    CHECK(read_entire_file(hello, &loaded) == File_Error::NONE);
    CHECK(loaded == "XYZYZ");
    destroy(&loaded);

    CHECK(open(&file, hello, File_Mode::READ_WRITE) == File_Error::NONE);
    CHECK(write(&file, "A", 1) == File_Error::NONE);
    close(&file);
    CHECK(read_entire_file(hello, &loaded) == File_Error::NONE);
    CHECK(loaded == "AYZYZ");
    destroy(&loaded);

    String utf8_name = join_paths(root, "файл.txt");
    CHECK(write_entire_file(utf8_name, "ю") == File_Error::NONE);
    CHECK(path_exists(utf8_name));
    CHECK(read_entire_file(utf8_name, &loaded) == File_Error::NONE);
    CHECK(loaded == "ю");
    destroy(&loaded);

    File_Info info;
    CHECK(get_file_info(hello, &info) == File_Error::NONE);
    CHECK(info.type == File_Type::FILE);
    CHECK(info.size == 5);
    CHECK(info.modification_time.nanoseconds > 946684800ll * 1000000000ll);
    CHECK(is_file(hello));
    CHECK(!is_directory(hello));
    CHECK(is_directory(root));
    CHECK(!is_file(root));
    CHECK(!path_exists("nostd_test_files/missing.txt"));

    String copied = join_paths(root, "copy.txt");
    CHECK(copy_file(hello, copied) == File_Error::NONE);
    CHECK(read_entire_file(copied, &loaded) == File_Error::NONE);
    CHECK(loaded == "AYZYZ");
    destroy(&loaded);
    String moved = join_paths(root, "moved.txt");
    CHECK(move_path(copied, moved) == File_Error::NONE);
    CHECK(!path_exists(copied));
    CHECK(path_exists(moved));
    CHECK(delete_file(moved) == File_Error::NONE);
    CHECK(!path_exists(moved));

    Mapped_File mapped;
    CHECK(map_file(&mapped, hello) == File_Error::NONE);
    CHECK(mapped.size == 5);
    CHECK(to_string_view(mapped) == "AYZYZ");
    unmap_file(&mapped);

    String empty_path = join_paths(root, "empty.txt");
    CHECK(write_entire_file(empty_path, "") == File_Error::NONE);
    CHECK(map_file(&mapped, empty_path) == File_Error::NONE);
    CHECK(mapped.data == nullptr);
    CHECK(mapped.size == 0);
    unmap_file(&mapped);

    String buffered_path = join_paths(root, "buffered.txt");
    CHECK(open(&file, buffered_path, File_Mode::WRITE) == File_Error::NONE);
    u8 storage[8] = {};
    Buffered_Writer writer;
    writer.allocator = TEMPORARY_ALLOCATOR;
    init(&writer, &file, 8);
    CHECK(writer.allocator.proc == temporary_allocator_proc);
    destroy(&writer);
    writer.allocator = TEMPORARY_ALLOCATOR;
    init(&writer, &file, storage);
    CHECK(writer.allocator.proc == nullptr);
    const u8 first[] = {'1', '2', '3', '4', '5'};
    CHECK(write(&writer, first) == File_Error::NONE);
    CHECK(write(&writer, "67890ABCDE", 10) == File_Error::NONE);
    CHECK(print(&writer, "%", 42) == File_Error::NONE);
    CHECK(flush(&writer) == File_Error::NONE);
    destroy(&writer);
    close(&file);
    CHECK(read_entire_file(buffered_path, &loaded) == File_Error::NONE);
    CHECK(loaded == "1234567890ABCDE42");
    destroy(&loaded);

    String lines_path = join_paths(root, "lines.txt");
    CHECK(write_entire_file(lines_path, "one\r\ntwo\nthree-is-longer-than-eight\nlast") == File_Error::NONE);
    CHECK(open(&file, lines_path, File_Mode::READ) == File_Error::NONE);
    Buffered_Reader reader;
    reader.allocator = TEMPORARY_ALLOCATOR;
    init(&reader, &file, 8);
    CHECK(reader.allocator.proc == temporary_allocator_proc);
    destroy(&reader);
    reader.allocator = TEMPORARY_ALLOCATOR;
    init(&reader, &file, storage);
    CHECK(reader.allocator.proc == nullptr);
    CHECK(read(&reader, {}, &got) == File_Error::NONE && got == 0);
    String line;
    init(&line);
    CHECK(read_line(&reader, &line));
    CHECK(line == "one");
    CHECK(read_line(&reader, &line));
    CHECK(line == "two");
    CHECK(read_line(&reader, &line));
    CHECK(line == "three-is-longer-than-eight");
    CHECK(read_line(&reader, &line));
    CHECK(line == "last");
    CHECK(!read_line(&reader, &line));
    CHECK(reader.error == File_Error::NONE);
    destroy(&line);
    destroy(&reader);
    close(&file);

    String deep = join_paths("nostd_test_files/a/b", "deep.txt");
    CHECK(write_entire_file(deep, "deep") == File_Error::NONE);
    CHECK(delete_directory("nostd_test_files/a") == File_Error::DIRECTORY_NOT_EMPTY);
    CHECK(make_directory(hello) == File_Error::ALREADY_EXISTS);

    Visit_Count count;
    CHECK(visit_directory(root, count_visit, &count, {.recursive = true}) == File_Error::NONE);
    CHECK(count.files >= 4);
    CHECK(count.directories >= 2);
    CHECK(count.saw_deep);
    CHECK(count.saw_b);

    int seen = 0;
    CHECK(visit_directory(root, stop_visit, &seen) == File_Error::NONE);
    CHECK(seen == 1);

    Visit_Count skipped;
    CHECK(visit_directory(root, skip_visit, &skipped, {.recursive = true}) == File_Error::NONE);
    CHECK(skipped.skipped_hit == 1);
    CHECK(!skipped.saw_deep);
    CHECK(!skipped.saw_b);

    auto listed_one = [](const Directory_Entry &entry) noexcept -> Visit_Result {
        CHECK(entry.path.size >= entry.name.size);
        return Visit_Result::CONTINUE;
    };
    CHECK(visit_directory(root, listed_one) == File_Error::NONE);

    Array<String> listed;
    CHECK(list_directory(root, &listed) == File_Error::NONE);
    CHECK(listed.size > 0);
    destroy_strings(&listed);

    String absolute;
    absolute.allocator = TEMPORARY_ALLOCATOR;
    const auto mark = get_temporary_mark();
    CHECK(get_absolute_path(hello, &absolute) == File_Error::NONE);
    CHECK(absolute.allocator.proc == temporary_allocator_proc);
    CHECK(get_temporary_mark().ptr != mark.ptr);
    CHECK(is_absolute_path(absolute));
    CHECK(get_file_name(absolute) == "hello.txt");
    destroy(&absolute);

    CHECK(set_working_directory(root) == File_Error::NONE);
    String inside;
    inside.allocator = TEMPORARY_ALLOCATOR;
    const auto before = get_temporary_mark();
    CHECK(get_working_directory(&inside) == File_Error::NONE);
    CHECK(inside.allocator.proc == temporary_allocator_proc);
    CHECK(get_temporary_mark().ptr != before.ptr);
    CHECK(is_absolute_path(inside));
    CHECK(set_working_directory(cwd) == File_Error::NONE);
    destroy(&inside);

    CHECK(delete_directory_recursive(root) == File_Error::NONE);
    CHECK(!path_exists(root));

    destroy(&cwd);
    destroy(&hello);
    destroy(&utf8_name);
    destroy(&copied);
    destroy(&moved);
    destroy(&empty_path);
    destroy(&buffered_path);
    destroy(&lines_path);
    destroy(&deep);
}
