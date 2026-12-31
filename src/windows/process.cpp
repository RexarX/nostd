#include <nostd/process.hpp>

#include <nostd/assert.hpp>
#include <nostd/defer.hpp>
#include <nostd/panic.hpp>
#include <nostd/sleep.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/time.hpp>
#include <nostd/types.hpp>
#include <nostd/unicode.hpp>
#include <nostd/windows.hpp>
#include <nostd/mem/aligned_alloc.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/temporary_storage.hpp>
#include <nostd/detail/slice_type.hpp>

#include "../windows_api.hpp"

namespace nostd {

namespace {

using windows::Dword;

[[nodiscard]] bool read_available(Process_Pipe *pipe, Slice<char> buffer, usize *count) noexcept {
    NOSTD_ASSERT(pipe != nullptr && count != nullptr);
    if (!pipe->handle || !buffer.size) return true;

    Dword available = 0;
    if (::PeekNamedPipe(pipe->handle, nullptr, 0, nullptr, &available, nullptr)) {
        if (!available) return true;
        if (buffer.size < available) available = static_cast<Dword>(buffer.size);
        Dword bytes = 0;
        if (::ReadFile(pipe->handle, buffer.data, available, &bytes, nullptr)) {
            *count = bytes;
            return true;
        }
    }
    if (windows::get_last_error() != windows::ERROR_BROKEN_PIPE) return false;
    close(pipe);
    return true;
}

} // namespace

bool init(Process *process,
        Slice<const String_View> args,
        String_View working_directory,
        Process_Options options) noexcept {
    NOSTD_ASSERT(process != nullptr && process->id == 0);
    if (!detail::is_valid_command(args, working_directory) || contains(args[0], '"')) return false;

    NOSTD_TEMPORARY_SCOPE();
    usize bytes = 0;
    for (usize index = 0; index < args.size; index += 1) {
        if (args[index].size > 3 * windows::MAX_COMMAND_LINE_UNITS - bytes) return false;
        bytes += args[index].size + 1;
        if (bytes > 3 * windows::MAX_COMMAND_LINE_UNITS) return false;
    }
    const auto allocator = get_temporary_allocator();
    const bool raw       = options.quoting == Process_Argument_Quoting::NEVER_QUOTE;
    // Always delimit the executable so a space in its path cannot select another program.
    String command = get_quoted_command_string({args.data, raw ? usize{1} : args.size}, allocator);
    if (raw) {
        for (usize index = 1; index < args.size; index += 1) {
            append(&command, ' ');
            append(&command, args[index]);
        }
    }
    const auto wide = utf8_to_utf16(create_slice(command.data, command.size), allocator);
    if (wide.size >= windows::MAX_COMMAND_LINE_UNITS) return false;
    const wchar *directory = working_directory.size ? windows::to_native_path(working_directory).data : nullptr;

    windows::Startup_Info_Ex startup;
    windows::Process_Information info;
    void *child[3] = {};
    void *job      = nullptr;
    Dword flags    = 0;
    defer {
        if (startup.attributes) ::DeleteProcThreadAttributeList(startup.attributes);
        for (void *handle : child) {
            if (handle) ::CloseHandle(handle);
        }
        if (!process->id) {
            if (job) ::CloseHandle(job);
            destroy(process);
        }
    };
    startup.startup.size = sizeof(startup.startup);
    const Dword count = static_cast<Dword>(options.pipe_stdio) + static_cast<Dword>(options.kill_on_parent_exit);
    if (count) {
        usize size = 0;
        ::InitializeProcThreadAttributeList(nullptr, count, 0, &size);
        if (!size) return false;
        void *list = allocate_temporary(size);
        if (!list) {
            NOSTD_PANIC("Temporary allocation failed!");
            return false;
        }

        if (!::InitializeProcThreadAttributeList(list, count, 0, &size)) return false;
        startup.attributes   = list;
        startup.startup.size = sizeof(startup);
        flags                = windows::EXTENDED_STARTUPINFO_PRESENT;
    }

    if (options.pipe_stdio) {
        if (!::CreatePipe(&child[0], &process->input.handle, nullptr, 0)  ||
            !::CreatePipe(&process->output.handle, &child[1], nullptr, 0) ||
            !::CreatePipe(&process->error.handle, &child[2], nullptr, 0)) return false;
        Dword mode = windows::PIPE_NOWAIT;
        if (!::SetNamedPipeHandleState(process->input.handle, &mode, nullptr, nullptr)) return false;
        for (void *handle : child) {
            if (!::SetHandleInformation(handle, windows::HANDLE_FLAG_INHERIT, windows::HANDLE_FLAG_INHERIT)) return false;
        }
        // Only these three handles may pass to the child, even during concurrent launches.
        if (!::UpdateProcThreadAttribute(startup.attributes, 0, windows::HANDLE_LIST, child, sizeof(child), nullptr, nullptr)) return false;
        startup.startup.flags           = windows::STARTF_USESTDHANDLES;
        startup.startup.standard_input  = child[0];
        startup.startup.standard_output = child[1];
        startup.startup.standard_error  = child[2];
    }
    if (options.kill_on_parent_exit) {
        job = ::CreateJobObjectW(nullptr, nullptr);
        if (!job) return false;
        windows::Job_Limits limits;
        limits.flags = windows::KILL_ON_JOB_CLOSE;
        if (!::SetInformationJobObject(job, windows::EXTENDED_LIMIT_INFORMATION, &limits, sizeof(limits))) return false;
        if (!::UpdateProcThreadAttribute(startup.attributes, 0, windows::JOB_LIST, &job, sizeof(job), nullptr, nullptr)) return false;
    }
    if (!::CreateProcessW(nullptr, reinterpret_cast<wchar *>(wide.data), nullptr, nullptr, options.pipe_stdio,
                          flags, nullptr, directory, &startup.startup, &info)) return false;
    ::CloseHandle(info.thread);
    process->id     = info.process_id;
    process->handle = info.process;
    process->job    = job;
    return true;
}

void close(Process_Pipe *pipe) noexcept {
    NOSTD_ASSERT(pipe != nullptr);

    if (pipe->handle) ::CloseHandle(pipe->handle);
    pipe->handle = nullptr;
    pipe->eof    = true;
}

ssize write(Process_Pipe *pipe, String_View data) noexcept {
    NOSTD_ASSERT(pipe != nullptr);
    if (!pipe->handle) return -1;

    const auto size = static_cast<Dword>(data.size > S32_MAX ? S32_MAX : data.size);
    Dword written = 0;
    if (!::WriteFile(pipe->handle, data.data, size, &written, nullptr)) return -1;
    return static_cast<ssize>(written);
}

Process_Result wait(Process *process, Duration timeout) noexcept {
    NOSTD_ASSERT(process != nullptr);
    if (!process->id) return {};

    const auto start = now_monotonic();
    Dword status     = 0;
    do {
        const Duration left = get_remaining_time(start, timeout);
        Dword wait_ms       = windows::WAIT_FOREVER;
        if (left.nanoseconds >= 0) {
            constexpr Dword MAX_WAIT_MS = windows::WAIT_FOREVER - 1;
            const s64 count_ms          = to_milliseconds(left) + (left.nanoseconds % NANOSECONDS_PER_MILLISECOND != 0);
            wait_ms = count_ms > MAX_WAIT_MS ? MAX_WAIT_MS : static_cast<Dword>(count_ms);
        }
        status = ::WaitForSingleObject(process->handle, wait_ms);
    } while (status == windows::WAIT_TIMED_OUT && get_remaining_time(start, timeout).nanoseconds > 0);
    if (status == windows::WAIT_TIMED_OUT) {
        return {
            .status    = Process_Status::RUNNING,
            .timed_out = true
        };
    }

    Dword code        = 0;
    const bool exited = status == windows::WAIT_SIGNALED && ::GetExitCodeProcess(process->handle, &code);
    ::CloseHandle(process->handle);
    if (process->job) ::CloseHandle(process->job);
    close(&process->input);
    close(&process->output);
    close(&process->error);
    *process = {};
    if (!exited) return {.status = Process_Status::FAILED_TO_WAIT};
    return {
        .status    = Process_Status::EXITED,
        .exit_code = static_cast<s32>(code)
    };
}

bool kill(const Process &process) noexcept {
    NOSTD_ASSERT(process.handle != nullptr);
    return ::TerminateProcess(process.handle, 1) != 0;
}

[[noreturn]] void exit(s32 exit_code) noexcept {
    ::ExitProcess(static_cast<u32>(exit_code));
}

[[noreturn]] void abort() noexcept {
    ::TerminateProcess(::GetCurrentProcess(), 3);
    exit(3);
}

Process_Id get_process_id() noexcept {
    return ::GetCurrentProcessId();
}

String get_env(String_View name, Allocator allocator) noexcept {
    if (!detail::is_valid_env_name(name)) return {};

    auto key = utf8_to_utf16(create_slice(name.data, name.size), HEAP_ALLOCATOR);
    defer { destroy(&key); };
    const auto *wide = reinterpret_cast<const wchar *>(key.data);
    StringW buffer;
    init_with_allocator(&buffer, HEAP_ALLOCATOR);
    defer { destroy(&buffer); };

    Dword needed = ::GetEnvironmentVariableW(wide, nullptr, 0);
    while (needed > 1) {
        reserve(&buffer, needed - 1);
        const Dword written = ::GetEnvironmentVariableW(wide, buffer.data, needed);
        if (written >= needed) {
            needed = written;
            continue;
        }
        if (!written) return {};
        const auto text = utf16_to_utf8(create_slice(buffer.data, written), allocator);
        String result;
        result.data      = text.data;
        result.size      = text.size;
        result.capacity  = text.size;
        result.allocator = allocator;
        return result;
    }
    if (!needed) return {};
    String empty;
    init(&empty, 1, allocator);
    return empty;
}

Process_Read detail::read_pipes(
        Process_Pipe *output,
        Slice<char> out,
        Process_Pipe *error,
        Slice<char> err,
        Duration timeout) noexcept {
    NOSTD_ASSERT(output != nullptr && error != nullptr);

    const auto start    = now_monotonic();
    Process_Read result = {.success = true};
    while (true) {
        if (!read_available(output, out, &result.output_bytes) || !read_available(error, err, &result.error_bytes)) return {};
        if (result.output_bytes || result.error_bytes || ((!output->handle || !out.size) && (!error->handle || !err.size))) return result;
        const Duration left = get_remaining_time(start, timeout);
        if (!left.nanoseconds) {
            return {
                .success   = true,
                .timed_out = true
            };
        }
        // shortcut: poll synchronous pipes, use overlapped I/O for sub-millisecond latency.
        sleep_for(milliseconds(1));
    }
}

} // namespace nostd
