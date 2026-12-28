#include <nostd/process.hpp>

#include <nostd/array.hpp>
#include <nostd/filesystem.hpp>
#include <nostd/io.hpp>
#include <nostd/platform.hpp>
#include <nostd/sleep.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/time.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/temporary_storage.hpp>

#include "check.hpp"

#if NOSTD_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#endif

using namespace nostd;

namespace {

constexpr String_View VALID_COMMAND[]   = {"program", ""};
constexpr String_View INVALID_COMMAND[] = {"program", create_string_view("arg\0tail", 8)};

static_assert(detail::is_valid_env_name("NAME"));
static_assert(!detail::is_valid_env_name("NAME=value"));
static_assert(!detail::is_valid_env_name(create_string_view("NAME\0tail", 9)));
static_assert(detail::is_valid_command(VALID_COMMAND, {}));
static_assert(!detail::is_valid_command(VALID_COMMAND, create_string_view("dir\0tail", 8)));
static_assert(!detail::is_valid_command(INVALID_COMMAND, {}));

bool check_env() {
    NOSTD_TEMPORARY_SCOPE();
    const auto allocator = get_temporary_allocator();
    const auto name      = create_string_view("NOSTD_TEST_ENV_suffix", 14);
#if NOSTD_OS_WINDOWS
    if (!::SetEnvironmentVariableW(L"NOSTD_TEST_ENV", L"héllo=世界")) return false;
#else
    if (::setenv("NOSTD_TEST_ENV", "héllo=世界", 1) != 0) return false;
#endif
    String value = get_env(name);
    const auto invalid = create_string_view("NOSTD_TEST_ENV\0suffix", 21);
    if (get_env(invalid, allocator).data || get_env("NOSTD_TEST_ENV=", allocator).data) return false;
#if NOSTD_OS_WINDOWS
    if (!::SetEnvironmentVariableW(L"NOSTD_TEST_ENV", L"")) return false;
#else
    if (::setenv("NOSTD_TEST_ENV", "", 1) != 0) return false;
#endif
    const bool copied = value == "héllo=世界" && value.data[value.size] == '\0';
    destroy(&value);
    const String empty = get_env(name, allocator);
    if (!empty.data || empty.size != 0 || empty.data[0] != '\0' || empty.allocator.proc != allocator.proc) return false;
#if NOSTD_OS_WINDOWS
    if (!::SetEnvironmentVariableW(L"NOSTD_TEST_ENV", nullptr)) return false;
#else
    if (::unsetenv("NOSTD_TEST_ENV") != 0) return false;
#endif
    return copied && !get_env(name, allocator).data && !get_env("", allocator).data;
}

} // namespace

void run_process_child(int argc, char **argv) {
    if (String_View{argv[1]} != "--nostd-child") return;
    const String_View mode = argc > 2 ? argv[2] : "";
    if (argc == 3 && mode == "env") nostd::exit(check_env() ? 0 : 1);
    if (argc == 3 && mode == "tee") {
        const String_View echo[] = {argv[0], "--nostd-child", "echo"};
        Process_Output capture;
        const auto result = run_command(echo, {}, {.capture = &capture, .print_captured_output = true});
        destroy(&capture);
        nostd::exit(result.exit_code);
    }
    if (argc == 3 && mode == "partial") {
#if NOSTD_OS_POSIX
        ::close(STDIN_FILENO);
#endif
        write_stdout("started");
        sleep_for(seconds(30));
        nostd::exit(1);
    }
#if NOSTD_OS_WINDOWS
    if (argc == 4 && mode == "raw" && String_View{argv[3]} == "a b") nostd::exit(19);
#endif
    if (argc == 3 && mode == "echo") {
        char bytes[128] = {};
        const usize count = read(STDIN, bytes, sizeof(bytes));
        write_stdout(create_string_view(bytes, count));
        write_stderr("done");
        nostd::exit(0);
    }
    if (argc == 3 && mode == "flood") {
        char bytes[4096] = {};
        for (int i = 0; i < 32; i += 1) {
            write_stdout(create_string_view(bytes, sizeof(bytes)));
            write_stderr(create_string_view(bytes, sizeof(bytes)));
        }
        nostd::exit(23);
    }
#if NOSTD_OS_LINUX
    if (argc == 3 && mode == "parent") {
        const String_View sleeper[] = {argv[0], "--nostd-child", "sleep"};
        Process child;
        if (!init(&child, sleeper, {}, {.kill_on_parent_exit = true})) nostd::exit(2);
        // The grandchild holds the output pipes until parent death terminates it.
        nostd::exit(0);
    }
#endif
    if (argc == 3 && mode == "sleep") {
        sleep_for(seconds(30));
        nostd::exit(1);
    }
    if (argc == 3 && mode == "abort") nostd::abort();
    if (argc != 8 || mode != "" || String_View{argv[3]} != "a b\tc" ||
        String_View{argv[4]} != "a\\\"b" || String_View{argv[5]} != "trailing \\\\" ||
        String_View{argv[6]} != "\"quoted\"" || String_View{argv[7]} != "$HOME & *" ||
        !is_file(get_file_name(argv[0]))) nostd::exit(2);
    nostd::exit(37);
}

namespace {

void test_command_strings() {
    const String_View words[] = {"test", "", "a b", "a\\\"b", "trailing \\\\", "\"quoted\"", "foo\\", "$HOME"};
    String command = get_quoted_command_string(words);
    Array<String_View> parsed;
    init(&parsed);
    CHECK(break_command_into_strings({command.data, command.size}, &parsed));
    CHECK(parsed.size == 8);
    if (parsed.size == 8) {
        for (usize i = 0; i < parsed.size; i += 1) {
            CHECK(parsed.data[i] == words[i]);
        }
    }
    clear(&parsed);
    char invalid[] = "one \"two";
    CHECK(!break_command_into_strings({invalid, sizeof(invalid) - 1}, &parsed));
    CHECK(parsed.size == 0);
    destroy(&parsed);
    destroy(&command);
}

void test_process_io(String_View path) {
    Process child;
    CHECK(wait(&child).status == Process_Status::UNSTARTED);
    const String_View echo[] = {path, "--nostd-child", "echo"};
    const bool started = init(&child, echo, {}, {.pipe_stdio = true});
    CHECK(started);
    if (!started) return;
    char buffer[32];
    CHECK(read(&child.output, buffer, milliseconds(5)).timed_out);
    CHECK(write(&child.input, "ping") == 4);
    close(&child.input);
    const auto reply = read(&child.output, buffer, seconds(5));
    CHECK(reply.success && create_string_view(buffer, reply.output_bytes) == "ping");
    const auto end = read(&child.output, buffer, seconds(5));
    CHECK(end.success && child.output.eof);
    const auto finished = wait(&child);
    CHECK(finished.status == Process_Status::EXITED && finished.exit_code == 0);
    CHECK(!child.id && !child.error.handle);

    CHECK(init(&child, path, "--nostd-child", "sleep"));
    const auto pending = wait(&child, milliseconds(10));
    CHECK(pending.status == Process_Status::RUNNING && pending.timed_out);
    destroy(&child);
    CHECK(try_wait(&child).status == Process_Status::UNSTARTED);

    Process_Output capture;
    const String_View tee[] = {path, "--nostd-child", "tee"};
    const auto result = run_command(tee, {}, {.capture = &capture, .timeout = seconds(5)});
    CHECK(result.status == Process_Status::EXITED && !result.timed_out);
    CHECK(capture.output.size == 0 && capture.error == "done");
    destroy(&capture);

    const String_View partial[] = {path, "--nostd-child", "partial"};
    const auto expired = run_command(partial, {}, {.capture = &capture, .timeout = seconds(1)});
    CHECK(expired.timed_out && capture.output == "started");
    destroy(&capture);
#if NOSTD_OS_POSIX
    if (init(&child, partial, {}, {.pipe_stdio = true})) {
        const auto ready = read(&child.output, buffer, seconds(5));
        CHECK(ready.output_bytes == 7);
        CHECK(write(&child.input, "closed") == -1);
        destroy(&child);
    } else {
        CHECK(false);
    }
#else
    const String_View raw[] = {path, "--nostd-child", "raw", "\"a b\""};
    CHECK(run_command(raw, {}, {.quoting = Process_Argument_Quoting::NEVER_QUOTE}).exit_code == 19);
#endif

    NOSTD_TEMPORARY_SCOPE();
    const String_View flood[] = {path, "--nostd-child", "flood"};
    const auto large = run_command(flood, {}, {
        .capture = &capture, .allocator = get_temporary_allocator(), .timeout = seconds(5),
        .kill_on_parent_exit = !NOSTD_OS_MACOS,
    });
    CHECK(large.status == Process_Status::EXITED && large.exit_code == 23);
    CHECK(capture.output.size == 131072 && capture.error.size == 131072);
    CHECK(capture.output.allocator.proc == get_temporary_allocator().proc);
    destroy(&capture);

    const String_View sleeper[] = {path, "--nostd-child", "sleep"};
    const auto timeout = run_command(sleeper, {}, {.capture = &capture, .timeout = milliseconds(20)});
    CHECK(timeout.timed_out && timeout.status != Process_Status::RUNNING);
    destroy(&capture);
    CHECK(run_command(sleeper, {}, {.timeout = milliseconds(10)}).timed_out);
#if NOSTD_OS_POSIX
    const String_View missing[] = {"./nostd-missing-executable"};
    CHECK(!init(&child, missing, {}, {.pipe_stdio = true, .kill_on_parent_exit = NOSTD_OS_LINUX}));
    CHECK(!child.id && !child.input.handle && !child.output.handle && !child.error.handle);
    const String_View print[] = {"printf", "%s", "PATH lookup"};
    const auto found = run_command(print, {}, {
        .capture             = &capture,
        .timeout             = seconds(5),
        .kill_on_parent_exit = NOSTD_OS_LINUX,
    });
    CHECK(found.status == Process_Status::EXITED && capture.output == "PATH lookup");
    destroy(&capture);
#endif
#if NOSTD_OS_MACOS
    CHECK(!init(&child, echo, {}, {.pipe_stdio = true, .kill_on_parent_exit = true}));
    CHECK(!child.id && !child.input.handle && !child.output.handle && !child.error.handle);
#elif NOSTD_OS_LINUX
    const String_View parent[] = {path, "--nostd-child", "parent"};
    const auto done = run_command(parent, {}, {.capture = &capture, .timeout = seconds(5)});
    CHECK(!done.timed_out && done.status == Process_Status::EXITED && done.exit_code == 0);
    destroy(&capture);
#endif
}

} // namespace

void test_process(const char *executable) {
    test_command_strings();
    CHECK(get_process_id() != 0);
    String path;
    CHECK(get_absolute_path(executable, &path) == File_Error::NONE);
    if (path.size == 0) return;
    const auto env = run_command(path, "--nostd-child", "env");
    CHECK(env.status == Process_Status::EXITED && env.exit_code == 0);
    test_process_io(path);

    const String_View args[] = {
        path, "--nostd-child", "", "a b\tc", "a\\\"b", "trailing \\\\", "\"quoted\"", "$HOME & *",
    };
    const auto result = run_command(args, get_parent(path));
    CHECK(result.status == Process_Status::EXITED);
    CHECK(result.exit_code == 37);

    Process child;
    const String_View missing[] = {"./nostd-missing-executable"};
    const String_View invalid[] = {path, "--nostd-child", create_string_view("a\0b", 3)};
    CHECK(run_command({}).status == Process_Status::FAILED_TO_LAUNCH);
    CHECK(run_command(invalid).status == Process_Status::FAILED_TO_LAUNCH);
    CHECK(run_command(args, path).status == Process_Status::FAILED_TO_LAUNCH);
    CHECK(run_command(missing).status == Process_Status::FAILED_TO_LAUNCH);

    const String_View sleeper[] = {path, "--nostd-child", "sleep"};
    CHECK(init(&child, sleeper));
    if (child.id != 0) {
        CHECK(child.id != get_process_id());
        CHECK(try_wait(&child).status == Process_Status::RUNNING);
        CHECK(nostd::kill(child));
        auto killed = try_wait(&child);
        while (killed.status == Process_Status::RUNNING) {
            sleep_for(milliseconds(1));
            killed = try_wait(&child);
        }
#if NOSTD_OS_POSIX
        CHECK(killed.status == Process_Status::SIGNALED);
        CHECK(killed.signal == SIGKILL);
#else
        CHECK(killed.status == Process_Status::EXITED);
        CHECK(killed.exit_code == 1);
#endif
        CHECK(child.id == 0);
    }

    const auto aborted = run_command(path, "--nostd-child", "abort");
#if NOSTD_OS_POSIX
    CHECK(aborted.status == Process_Status::SIGNALED);
#else
    CHECK(aborted.status == Process_Status::EXITED);
    CHECK(aborted.exit_code == 3);
#endif
    destroy(&path);
}
