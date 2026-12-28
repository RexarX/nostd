#include <nostd/process.hpp>

#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/defer.hpp>
#include <nostd/panic.hpp>
#include <nostd/platform.hpp>
#include <nostd/posix.hpp>
#include <nostd/sleep.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/time.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/temporary_storage.hpp>
#include <nostd/detail/slice_type.hpp>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#if NOSTD_OS_MACOS
#include <crt_externs.h>
#else
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif

namespace nostd {

namespace {

struct Channels {
    int parent[3] = {-1, -1, -1};
    int child[3]  = {-1, -1, -1};
};

[[nodiscard]] bool open_channels(Channels *channels) noexcept {
    NOSTD_ASSERT(channels != nullptr);

    for (int i = 0; i < 3; i += 1) {
        int pair[2];
#if NOSTD_OS_LINUX
        if (i == 0) {
            if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) return false;
        } else if (::pipe2(pair, O_CLOEXEC) != 0) return false;
#else
        if (i == 0) {
            if (::socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return false;
        } else if (::pipe(pair) != 0) return false;
#endif
        channels->parent[i] = pair[i == 0 ? 1 : 0];
        channels->child[i]  = pair[i == 0 ? 0 : 1];
        // Keep all source descriptors outside the dup2 destinations, even with closed stdio.
        int *ends[] = {&channels->parent[i], &channels->child[i]};
        for (int *fd : ends) {
            if (*fd < 3) {
                const int copy = ::fcntl(*fd, F_DUPFD_CLOEXEC, 3);
                if (copy < 0) return false;
                ::close(*fd);
                *fd = copy;
            }
#if NOSTD_OS_MACOS
            if (::fcntl(*fd, F_SETFD, FD_CLOEXEC) < 0) return false;
#endif
        }
        const int fd    = channels->parent[i];
        const int flags = ::fcntl(fd, F_GETFL);
        if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return false;
    }
#if NOSTD_OS_MACOS
    const int enabled = 1;
    if (::setsockopt(channels->parent[0], SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) return false;
#endif
    return true;
}

#if NOSTD_OS_LINUX
// posix_spawn has no parent-death attribute. Prepare PATH before fork and avoid
// execvp's implicit shell fallback for files without an executable format.
[[nodiscard]] pid_t launch_bound_child(char **argv, const char *directory, const Channels &channels) noexcept {
    const auto allocator = get_temporary_allocator();
    Array<char *> paths;
    init(&paths, 0, allocator);
    if (contains(argv[0], '/')) {
        append(&paths, argv[0]);
    } else {
        const String search_path = get_env("PATH", allocator);
        const char *path         = search_path.data;
        if (!path) path = "/bin:/usr/bin";

        while (true) {
            const char *end = path;
            while (*end && *end != ':') {
                end += 1;
            }

            // Each PATH entry needs its own buffer until execve tries it.
            String candidate;
            init_with_allocator(&candidate, allocator);
            if (end != path) {
                append(&candidate, create_string_view(path, static_cast<usize>(end - path)));
                append(&candidate, '/');
            }
            append(&candidate, argv[0]);
            append(&paths, candidate.data);
            if (!*end) break;
            path = end + 1;
        }
    }

    int errors[2] = {};
    if (::pipe2(errors, O_CLOEXEC) != 0) return -1;
    const pid_t parent = ::getpid();
    const pid_t pid    = ::fork();
    if (pid == 0) {
        ::close(errors[0]);
        bool ready = ::prctl(PR_SET_PDEATHSIG, SIGKILL) == 0 && ::getppid() == parent;
        if (ready && directory) ready = ::chdir(directory) == 0;
        for (int i = 0; ready && i < 3; i += 1) {
            if (channels.child[i] >= 0) ready = ::dup2(channels.child[i], i) >= 0;
        }
        for (usize i = 0; ready && i < paths.size; i += 1) {
            ::execve(paths.data[i], argv, ::environ);
            if (errno != ENOENT && errno != ENOTDIR && errno != EACCES) break;
        }
        while (::write(errors[1], "!", 1) < 0 && errno == EINTR) {}
        nostd::exit(127);
    }

    ::close(errors[1]);
    defer { ::close(errors[0]); };
    if (pid < 0) return -1;
    char byte = '\0';
    ssize_t count = 0;
    do {
        count = ::read(errors[0], &byte, 1);
    } while (count < 0 && errno == EINTR);
    if (count == 0) return pid;
    if (count < 0) ::kill(pid, SIGKILL);
    while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
    return -1;
}
#endif

[[nodiscard]] pid_t launch(
        char **argv,
        const char *directory,
        const Channels &channels,
        bool bound) noexcept {
    if (bound) {
#if NOSTD_OS_LINUX
        return launch_bound_child(argv, directory, channels);
#else
        return -1;
#endif
    }
    posix_spawn_file_actions_t actions;
    if (::posix_spawn_file_actions_init(&actions) != 0) return -1;
    defer { ::posix_spawn_file_actions_destroy(&actions); };
    if (directory && ::posix_spawn_file_actions_addchdir_np(&actions, directory) != 0) return -1;
    for (int i = 0; i < 3; i += 1) {
        if (channels.child[i] >= 0 && ::posix_spawn_file_actions_adddup2(&actions, channels.child[i], i) != 0) return -1;
    }
#if NOSTD_OS_MACOS
    char **environment = *_NSGetEnviron();
#else
    char **environment = ::environ;
#endif
    pid_t pid = 0;
    if (::posix_spawnp(&pid, argv[0], &actions, nullptr, argv, environment) != 0) return -1;
    return pid;
}

[[nodiscard]] int poll_until(pollfd *fds, nfds_t count, Duration timeout) noexcept {
    const auto start = now_monotonic();
    while (true) {
        const Duration left = get_remaining_time(start, timeout);
        int wait_ms         = -1;
        if (left.nanoseconds >= 0) {
            const s64 count_ms = to_milliseconds(left) + (left.nanoseconds % NANOSECONDS_PER_MILLISECOND != 0);
            wait_ms = count_ms > INT_MAX ? INT_MAX : static_cast<int>(count_ms);
        }
        const int result = ::poll(fds, count, wait_ms);
        if (result > 0 || (result < 0 && errno != EINTR)) return result;
        if (get_remaining_time(start, timeout).nanoseconds == 0) return 0;
    }
}

} // namespace

bool init(
        Process *process,
        Slice<const String_View> args,
        String_View working_directory,
        Process_Options options) noexcept {
    NOSTD_ASSERT(process != nullptr && process->id == 0);
    if (!detail::is_valid_command(args, working_directory)) return false;

    NOSTD_TEMPORARY_SCOPE();
    auto **argv = allocate_array_uninitialized<char *>(get_temporary_allocator(), args.size + 1);
    if (argv == nullptr) [[unlikely]] {
        NOSTD_PANIC("Temporary allocation failed!");
        return false;
    }
    for (usize index = 0; index < args.size; index += 1) {
        argv[index] = posix::to_native_path(args[index]).data;
    }
    argv[args.size] = nullptr;
    const char *directory = working_directory.size ? posix::to_native_path(working_directory).data : nullptr;

    Channels channels;
    defer {
        for (int i = 0; i < 3; i += 1) {
            if (channels.child[i] >= 0) ::close(channels.child[i]);
            if (channels.parent[i] >= 0) ::close(channels.parent[i]);
        }
    };
    if (options.pipe_stdio && !open_channels(&channels)) return false;
    const pid_t pid = launch(argv, directory, channels, options.kill_on_parent_exit);
    if (pid <= 0) return false;
    process->id = static_cast<Process_Id>(pid);
    if (options.pipe_stdio) {
        process->input.handle  = posix::to_stored_handle(channels.parent[0]);
        process->output.handle = posix::to_stored_handle(channels.parent[1]);
        process->error.handle  = posix::to_stored_handle(channels.parent[2]);
        for (int &fd : channels.parent) {
            fd = -1;
        }
    }
    return true;
}

void close(Process_Pipe *pipe) noexcept {
    NOSTD_ASSERT(pipe != nullptr);

    if (pipe->handle) ::close(posix::to_file_handle(pipe->handle));
    pipe->handle = 0;
    pipe->eof    = true;
}

ssize write(Process_Pipe *pipe, String_View data) noexcept {
    NOSTD_ASSERT(pipe != nullptr);
    if (!pipe->handle) return -1;

#if NOSTD_OS_LINUX
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    ssize_t count = 0;
    do {
        count = ::send(posix::to_file_handle(pipe->handle), data.data, data.size, flags);
    } while (count < 0 && errno == EINTR);
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
    return count;
}

Process_Result wait(Process *process, Duration timeout) noexcept {
    NOSTD_ASSERT(process != nullptr);
    if (!process->id) return {};

    const auto pid = static_cast<pid_t>(process->id);
    if (pid <= 0) return {.status = Process_Status::FAILED_TO_WAIT};
    const auto start = now_monotonic();
    const int flags  = timeout.nanoseconds < 0 ? 0 : WNOHANG;
    int status       = 0;
    while (true) {
        const pid_t result = ::waitpid(pid, &status, flags);
        if (result < 0 && errno == EINTR) continue;
        if (result > 0 && !WIFEXITED(status) && !WIFSIGNALED(status)) continue;
        if (result == 0) {
            const Duration left = get_remaining_time(start, timeout);
            if (!left.nanoseconds) {
                return {
                    .status    = Process_Status::RUNNING,
                    .timed_out = true
                };
            }
#if NOSTD_OS_LINUX && defined(SYS_pidfd_open)
            const int fd = static_cast<int>(::syscall(SYS_pidfd_open, pid, 0));
            if (fd >= 0) {
                pollfd event = {fd, POLLIN, 0};
                const int ready = poll_until(&event, 1, left);
                ::close(fd);
                if (ready >= 0) continue;
            }
#endif
            // shortcut: poll without pidfd support, use native events if many waits overlap.
            sleep_for(left < milliseconds(1) ? left : milliseconds(1));
            continue;
        }
        close(&process->input);
        close(&process->output);
        close(&process->error);
        *process = {};
        if (result < 0) return {.status = Process_Status::FAILED_TO_WAIT};
        if (WIFSIGNALED(status)) {
            return {
                .status = Process_Status::SIGNALED,
                .signal = WTERMSIG(status)
            };
        }
        return {
            .status    = Process_Status::EXITED,
            .exit_code = WEXITSTATUS(status)
        };
    }
}

bool kill(const Process &process) noexcept {
    const auto pid = static_cast<pid_t>(process.id);
    NOSTD_ASSERT(pid > 0);
    return pid > 0 && ::kill(pid, SIGKILL) == 0;
}

[[noreturn]] void exit(s32 exit_code) noexcept {
    ::_exit(exit_code);
}

Process_Id get_process_id() noexcept {
    return static_cast<Process_Id>(::getpid());
}

String get_env(String_View name, Allocator allocator) noexcept {
    if (!detail::is_valid_env_name(name)) return {};

    const char *value = nullptr;
    {
        NOSTD_TEMPORARY_SCOPE();
        value = ::getenv(posix::to_native_path(name).data);
    }
    if (!value) return {};
    if (*value) return create_string(value, allocator);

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

    Process_Pipe *pipes[] = {output, error};
    Slice<char> buffers[] = {out, err};
    pollfd fds[2]         = {};
    for (int i = 0; i < 2; i += 1) {
        fds[i].fd     = buffers[i].size ? posix::to_file_handle(pipes[i]->handle) : -1;
        fds[i].events = POLLIN;
    }
    if (fds[0].fd < 0 && fds[1].fd < 0) return {.success = true};
    const int ready = poll_until(fds, 2, timeout);
    if (ready < 0)  return {};
    if (ready == 0) {
        return {
            .success = true,
            .timed_out = true
        };
    }

    Process_Read result = {.success = true};
    for (int i = 0; i < 2; i += 1) {
        if (!fds[i].revents) continue;
        const auto count = ::read(fds[i].fd, buffers[i].data, buffers[i].size);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            return {};
        }
        if (count == 0) close(pipes[i]);
        if (i == 0) result.output_bytes = static_cast<usize>(count);
        else result.error_bytes = static_cast<usize>(count);
    }
    return result;
}

} // namespace nostd
