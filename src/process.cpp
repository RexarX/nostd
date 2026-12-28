#include <nostd/process.hpp>

#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/chars.hpp>
#include <nostd/io.hpp>
#include <nostd/string.hpp>
#include <nostd/time.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/slice_type.hpp>
#include <nostd/detail/string_view_type.hpp>

namespace nostd {

void destroy(Process *process) noexcept {
    NOSTD_ASSERT(process != nullptr);

    if (process->id != 0) {
        (void)kill(*process);
        (void)wait(process);
        return;
    }
    close(&process->input);
    close(&process->output);
    close(&process->error);
    *process = {};
}

void destroy(Process_Output *capture) noexcept {
    NOSTD_ASSERT(capture != nullptr);
    destroy(&capture->output);
    destroy(&capture->error);
}

Process_Result try_wait(Process *process) noexcept {
    Process_Result result = wait(process, {});
    result.timed_out = false;
    return result;
}

Process_Read read(Process *process, Slice<char> output, Slice<char> error, Duration timeout) noexcept {
    NOSTD_ASSERT(process != nullptr);
    return detail::read_pipes(&process->output, output, &process->error, error, timeout);
}

Process_Read read(Process_Pipe *pipe, Slice<char> buffer, Duration timeout) noexcept {
    NOSTD_ASSERT(pipe != nullptr);
    Process_Pipe unused;
    return detail::read_pipes(pipe, buffer, &unused, {}, timeout);
}

Process_Result run_command(
        Slice<const String_View> args,
        String_View working_directory,
        Command_Options options) noexcept {
    Process process;
    const bool capture = options.capture != nullptr;
    NOSTD_ASSERT(!capture || (!options.capture->output.data && !options.capture->error.data));
    const Process_Options launch = {capture, options.kill_on_parent_exit, options.quoting};
    if (!init(&process, args, working_directory, launch)) return {.status = Process_Status::FAILED_TO_LAUNCH};

    const auto start = now_monotonic();
    bool timed_out   = false;
    if (capture) {
        close(&process.input);
        const auto allocator = is_valid(options.allocator) ? options.allocator : get_allocator();
        init_with_allocator(&options.capture->output, allocator);
        init_with_allocator(&options.capture->error, allocator);
        char out[8192] = {};
        char err[8192] = {};
        while (!process.output.eof || !process.error.eof) {
            const Duration left = get_remaining_time(start, options.timeout);
            if (left.nanoseconds == 0) {
                timed_out = true;
                break;
            }
            const auto chunk = read(&process, out, err, left);
            if (!chunk.success) {
                destroy(&process);
                return {.status = Process_Status::IO_ERROR};
            }
            if (chunk.timed_out) {
                timed_out = true;
                break;
            }
            const auto output = create_string_view(out, chunk.output_bytes);
            const auto error  = create_string_view(err, chunk.error_bytes);
            append(&options.capture->output, output);
            append(&options.capture->error, error);
            if (options.print_captured_output) {
                write_stdout(output);
                write_stderr(error);
            }
        }
    }

    if (!timed_out) {
        const auto result = wait(&process, get_remaining_time(start, options.timeout));
        if (result.status != Process_Status::RUNNING) return result;
    }
    (void)kill(process);
    auto result = wait(&process);
    result.timed_out = true;
    return result;
}

String get_quoted_command_string(Slice<const String_View> args, Allocator allocator) noexcept {
    String command;
    init_with_allocator(&command, allocator);
    for (usize index = 0; index < args.size; index += 1) {
        if (index != 0) append(&command, ' ');
        const String_View arg = args[index];
        bool quote = arg.size == 0;
        for (usize i = 0; i < arg.size && !quote; i += 1) {
            quote = is_space(arg[i]) || arg[i] == '"';
        }
        if (!quote) {
            append(&command, arg);
            continue;
        }

        append(&command, '"');
        usize slashes = 0;
        for (usize i = 0; i < arg.size; i += 1) {
            // The CRT halves backslash runs before quotes, including the closing quote.
            if (arg[i] == '"') {
                for (usize count = 0; count <= slashes; count += 1) {
                    append(&command, '\\');
                }
            }
            append(&command, arg[i]);
            slashes = arg[i] == '\\' ? slashes + 1 : 0;
        }
        for (usize count = 0; count < slashes; count += 1) {
            append(&command, '\\');
        }
        append(&command, '"');
    }
    return command;
}

bool break_command_into_strings(Slice<char> command, Array<String_View> *args) noexcept {
    NOSTD_ASSERT(args != nullptr && args->size == 0);

    usize cursor = 0;
    usize end    = 0;
    while (cursor < command.size) {
        if (is_space(command[cursor])) {
            cursor += 1;
            continue;
        }
        const usize start = end;
        bool quoted = false;
        while (cursor < command.size && (quoted || !is_space(command[cursor]))) {
            const usize first = cursor;
            while (cursor < command.size && command[cursor] == '\\') cursor += 1;
            const usize count = cursor - first;
            const bool quote  = cursor < command.size && command[cursor] == '"';
            const usize kept  = quote ? count / 2 : count;
            for (usize i = 0; i < kept; i += 1) {
                command.data[end++] = '\\';
            }
            if (quote) {
                if (count % 2 == 0) quoted = !quoted;
                else command.data[end++] = '"';
                cursor += 1;
            } else if (count == 0) {
                if (command[cursor] == '\0') {
                    clear(args);
                    return false;
                }
                command.data[end++] = command[cursor++];
            }
        }
        if (quoted) {
            clear(args);
            return false;
        }
        append(args, create_string_view(command.data + start, end - start));
    }
    return true;
}

} // namespace nostd
