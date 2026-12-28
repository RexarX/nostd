#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/platform.hpp>
#include <nostd/string.hpp>
#include <nostd/time.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/slice_type.hpp>
#include <nostd/detail/string_view_type.hpp>

namespace nostd {

using Process_Id = u32;

struct Process_Pipe {
#if NOSTD_OS_WINDOWS
    void *handle = nullptr;
#else
    uptr handle  = 0; // Stored descriptor plus one.
#endif
    bool eof     = false;
};

// One owner. Do not copy or reap elsewhere. Disable automatic child reaping on POSIX.
struct Process {
    Process_Id id = 0;
#if NOSTD_OS_WINDOWS
    void *handle  = nullptr;
    void *job     = nullptr;
#endif
    Process_Pipe input;
    Process_Pipe output;
    Process_Pipe error;
};

enum class Process_Status : u8 {
    UNSTARTED,
    FAILED_TO_LAUNCH,
    RUNNING,
    EXITED,
    SIGNALED,
    FAILED_TO_WAIT,
    IO_ERROR,
};

struct Process_Result {
    Process_Status status = Process_Status::UNSTARTED;
    s32 exit_code         = 0;
    s32 signal            = 0;
    bool timed_out        = false;
};

enum class Process_Argument_Quoting : u8 {
    QUOTE_IF_NEEDED,
    // Windows only. Supply prequoted arguments after the executable name.
    NEVER_QUOTE,
};

struct Process_Options {
    bool pipe_stdio                  = false;
    bool kill_on_parent_exit         = false;
    Process_Argument_Quoting quoting = Process_Argument_Quoting::QUOTE_IF_NEEDED;
};

struct Process_Output {
    String output;
    String error;
};

struct Command_Options {
    Process_Output *capture          = nullptr;
    Allocator allocator;
    Duration timeout                 = nanoseconds(-1);
    bool print_captured_output       = false;
    bool kill_on_parent_exit         = false;
    Process_Argument_Quoting quoting = Process_Argument_Quoting::QUOTE_IF_NEEDED;
};

struct Process_Read {
    usize output_bytes = 0;
    usize error_bytes  = 0;
    bool success       = false;
    bool timed_out     = false;
};

// args[0] names the executable. Use an absolute path when changing directories.
// Quoting applies only on Windows. Parent-exit cleanup is opt-in on Windows and
// Linux (death of the launching thread). Unsupported requests fail at launch.
[[nodiscard]] NOSTD_API bool init(
        Process *process,
        Slice<const String_View> args,
        String_View working_directory = {},
        Process_Options options = {}) noexcept;

template <typename T>
concept Is_Process_Argument = requires(const T &arg) { String_View{arg}; };

template <Is_Process_Argument First, Is_Process_Argument... Rest>
[[nodiscard]] inline bool init(Process *process, const First &first, const Rest &...rest) noexcept {
    const String_View args[] = {first, rest...};
    return init(process, args);
}

// Kills and reaps a live child and closes all pipes. Safe on an empty process.
NOSTD_API void destroy(Process *process) noexcept;
NOSTD_API void destroy(Process_Output *capture) noexcept;
NOSTD_API void close(Process_Pipe *pipe) noexcept;

// Drain piped output before waiting. A completed wait consumes the process and pipes.
// Negative timeout waits indefinitely. A timeout leaves the child running.
[[nodiscard]] NOSTD_API Process_Result wait(Process *process, Duration timeout = nanoseconds(-1)) noexcept;
[[nodiscard]] NOSTD_API Process_Result try_wait(Process *process) noexcept;
[[nodiscard]] NOSTD_API bool kill(const Process &process) noexcept;

// Nonblocking, may write partially. Returns -1 on failure. Close input to send EOF.
[[nodiscard]] NOSTD_API ssize write(Process_Pipe *pipe, String_View data) noexcept;
// Reads available bytes from either stream. Empty buffers skip that stream.
// Each pipe tracks EOF. Single-pipe reads return their count in output_bytes.
[[nodiscard]] NOSTD_API Process_Read read(
        Process *process,
        Slice<char> output,
        Slice<char> error,
        Duration timeout = nanoseconds(-1)) noexcept;
[[nodiscard]] NOSTD_API Process_Read read(
        Process_Pipe *pipe,
        Slice<char> buffer,
        Duration timeout = nanoseconds(-1)) noexcept;

// A timeout kills and reaps the child. Capture must be empty. Destroy it afterwards,
// including on timeout or I/O error. Capture closes child stdin immediately.
[[nodiscard]] NOSTD_API Process_Result run_command(
        Slice<const String_View> args,
        String_View working_directory = {},
        Command_Options options = {}) noexcept;

template <Is_Process_Argument First, Is_Process_Argument... Rest>
[[nodiscard]] inline Process_Result run_command(const First &first, const Rest &...rest) noexcept {
    const String_View args[] = {first, rest...};
    return run_command(args);
}

// CRT quoting, without shell expansion. Splitting decodes in place. The returned
// views borrow the buffer. Unmatched quotes and embedded NULs fail.
[[nodiscard]] NOSTD_API String get_quoted_command_string(
        Slice<const String_View> args,
        Allocator allocator = get_allocator()) noexcept;

[[nodiscard]] NOSTD_API bool break_command_into_strings(
        Slice<char> command,
        Array<String_View> *args) noexcept;

// Exit without flushing stdio or running exit handlers. POSIX keeps the low 8 bits.
[[noreturn]] NOSTD_API void exit(s32 exit_code) noexcept;

#if NOSTD_OS_WINDOWS
[[noreturn]] NOSTD_API void abort() noexcept;
#else
[[noreturn]] inline void abort() noexcept { __builtin_trap(); }
#endif

[[nodiscard]] NOSTD_API Process_Id get_process_id() noexcept;

// Returns an owned copy. Missing or invalid names give null data. A present
// empty value has a trailing NUL and size zero. Call destroy on the result.
[[nodiscard]] NOSTD_API String get_env(String_View name, Allocator allocator = get_allocator()) noexcept;

namespace detail {

[[nodiscard]] constexpr bool is_valid_env_name(String_View name) noexcept {
    return name.size != 0 && !contains(name.data, name.size, '=') && !contains(name.data, name.size, '\0');
}

[[nodiscard]] constexpr bool is_valid_command(Slice<const String_View> args, String_View working_directory) noexcept {
    if (args.size == 0 || args[0].size == 0 || contains(working_directory.data, working_directory.size, '\0')) return false;
    for (usize index = 0; index < args.size; index += 1) {
        const String_View arg = args[index];
        if (contains(arg.data, arg.size, '\0')) return false;
    }
    return true;
}

[[nodiscard]] Process_Read read_pipes(
        Process_Pipe *output,
        Slice<char> out,
        Process_Pipe *error,
        Slice<char> err,
        Duration timeout) noexcept;

} // namespace detail

} // namespace nostd
