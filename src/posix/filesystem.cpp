#include "filesystem.hpp"

#include <nostd/assert.hpp>
#include <nostd/defer.hpp>
#include <nostd/hash_table.hpp>
#include <nostd/native.hpp>
#include <nostd/panic.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/mem/temporary_storage.hpp>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if NOSTD_OS_LINUX
#include <linux/magic.h>
#include <sys/inotify.h>
#include <sys/vfs.h>
#endif

namespace nostd {

struct File_Watch_State {
#if NOSTD_OS_LINUX
    int descriptor = 0;
    Hash_Table<int, String> paths;
#endif
    Hash_Table<String, File_Info> files;
};

} // namespace nostd

namespace nostd::posix {

namespace {

constexpr usize IO_CHUNK = 0x40000000u;

[[nodiscard]] File_Error to_file_error(u32 native_code) noexcept {
    switch (native_code) {
        case 0:         return File_Error::NONE;
        case ENOENT:    return File_Error::NOT_FOUND;
        case EACCES:
        case EPERM:
        case EROFS:     return File_Error::ACCESS_DENIED;
        case EEXIST:    return File_Error::ALREADY_EXISTS;
        case ENOTDIR:   return File_Error::NOT_A_DIRECTORY;
        case EISDIR:    return File_Error::IS_A_DIRECTORY;
        case ENOTEMPTY: return File_Error::DIRECTORY_NOT_EMPTY;
        case EBUSY:
        case ETXTBSY:   return File_Error::IN_USE;
        case ENOSPC:
        case EDQUOT:
        case ENOMEM:    return File_Error::NO_SPACE;
        case EMFILE:
        case ENFILE:    return File_Error::TOO_MANY_OPEN_FILES;
        case ENAMETOOLONG:
        case EINVAL:
        case ELOOP:     return File_Error::INVALID_PATH;
        default:        return File_Error::UNKNOWN;
    }
}

[[nodiscard]] File_Error last_error() noexcept {
    return to_file_error(get_last_error());
}

[[nodiscard]] File_Type type_from_mode(unsigned mode) noexcept {
    if (S_ISLNK(mode)) return File_Type::SYMLINK;
    if (S_ISDIR(mode)) return File_Type::DIRECTORY;
    if (S_ISREG(mode)) return File_Type::FILE;
    return File_Type::OTHER;
}

[[nodiscard]] File_Error copy_bytes(int from, int to) noexcept {
    u8 buffer[8192] = {};
    while (true) {
        const auto got = ::read(from, buffer, sizeof(buffer));
        if (got < 0) {
            if (errno == EINTR) continue;
            return last_error();
        }
        if (got == 0) break;

        auto pending = static_cast<usize>(got);
        u8 *pointer   = buffer;
        while (pending > 0) {
            const auto written = ::write(to, pointer, pending);
            if (written < 0) {
                if (errno == EINTR) continue;
                return last_error();
            }
            if (written == 0) return File_Error::NO_SPACE;
            pointer += written;
            pending -= static_cast<usize>(written);
        }
    }

    struct stat status = {};
    if (::fstat(from, &status) == 0) ::fchmod(to, status.st_mode & 0777);
    return File_Error::NONE;
}

[[nodiscard]] File_Error copy_descriptors(int from, int to) noexcept {
    const Copy_Status status = native::copy_contents(from, to);
    if (status == Copy_Status::DONE)   return File_Error::NONE;
    if (status == Copy_Status::FAILED) return last_error();
    if (::lseek(from, 0, SEEK_SET) < 0) return last_error();
    if (::ftruncate(to, 0) != 0) return last_error();
    return copy_bytes(from, to);
}

} // namespace

File_Error open_file(File *file, String_View path, File_Mode mode, bool sequential) noexcept {
    NOSTD_ASSERT(file != nullptr);
    NOSTD_ASSERT(file->handle == 0);
    if (is_empty(path)) return File_Error::INVALID_PATH;

    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);

    int flags = O_CLOEXEC;
    switch (mode) {
        using enum File_Mode;
        case READ:             flags |= O_RDONLY; break;
        case WRITE:            flags |= O_WRONLY | O_CREAT | O_TRUNC; break;
        case APPEND:           flags |= O_WRONLY | O_CREAT | O_APPEND; break;
        case READ_WRITE:       flags |= O_RDWR; break;
        case CREATE_EXCLUSIVE: flags |= O_WRONLY | O_CREAT | O_EXCL; break;
    }

    const int fd = ::open(native.data, flags, 0666);
    if (fd < 0) return last_error();
    if (sequential) native::advise_sequential(fd);
    file->handle = to_stored_handle(fd);
    return File_Error::NONE;
}

void close_file(const File &file) noexcept {
    ::close(to_file_handle(file.handle));
}

File_Error read_file(File *file, void *data, usize bytes, usize *bytes_read) noexcept {
    u8 *pointer   = static_cast<u8 *>(data);
    usize remaining = bytes;
    while (remaining > 0) {
        const usize chunk = remaining > IO_CHUNK ? IO_CHUNK : remaining;
        const auto got    = ::read(to_file_handle(file->handle), pointer, chunk);
        if (got < 0) {
            if (errno == EINTR) continue;
            return last_error();
        }
        if (got == 0) return File_Error::NONE;
        pointer += got;
        remaining -= static_cast<usize>(got);
        *bytes_read += static_cast<usize>(got);
        if (static_cast<usize>(got) < chunk) return File_Error::NONE;
    }
    return File_Error::NONE;
}

File_Error write_file(File *file, const void *data, usize bytes) noexcept {
    const u8 *pointer = static_cast<const u8 *>(data);
    usize remaining     = bytes;
    while (remaining > 0) {
        const usize chunk  = remaining > IO_CHUNK ? IO_CHUNK : remaining;
        const auto written = ::write(to_file_handle(file->handle), pointer, chunk);
        if (written < 0) {
            if (errno == EINTR) continue;
            return last_error();
        }
        if (written == 0) return File_Error::NO_SPACE;
        pointer += written;
        remaining -= static_cast<usize>(written);
    }
    return File_Error::NONE;
}

File_Error seek_file(File *file, s64 offset, Seek_Origin origin) noexcept {
    int whence = SEEK_SET;
    switch (origin) {
        using enum Seek_Origin;
        case START:   whence = SEEK_SET; break;
        case CURRENT: whence = SEEK_CUR; break;
        case END:     whence = SEEK_END; break;
    }
    const auto native_offset = static_cast<off_t>(offset);
    if (static_cast<s64>(native_offset) != offset) return File_Error::UNKNOWN;
    if (::lseek(to_file_handle(file->handle), native_offset, whence) < 0) return last_error();
    return File_Error::NONE;
}

File_Error sync_file(File *file) noexcept {
    if (::fsync(to_file_handle(file->handle)) != 0) return last_error();
    return File_Error::NONE;
}

File_Error get_file_position(const File &file, u64 *position) noexcept {
    const off_t result = ::lseek(to_file_handle(file.handle), 0, SEEK_CUR);
    if (result < 0) return last_error();
    *position = static_cast<u64>(result);
    return File_Error::NONE;
}

File_Error get_file_size(const File &file, u64 *size) noexcept {
    struct stat status = {};
    if (::fstat(to_file_handle(file.handle), &status) != 0) return last_error();
    if (status.st_size < 0) return File_Error::UNKNOWN;
    *size = static_cast<u64>(status.st_size);
    return File_Error::NONE;
}

File_Error get_path_info(String_View path, File_Info *info) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);

    struct stat status = {};
    if (::lstat(native.data, &status) != 0) return last_error();
    if (status.st_size < 0) return File_Error::UNKNOWN;
    info->size              = static_cast<u64>(status.st_size);
    info->modification_time = native::get_modification_time(status);
    info->type              = type_from_mode(status.st_mode);
    return File_Error::NONE;
}

File_Error delete_file(String_View path) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);
    if (::unlink(native.data) != 0) return last_error();
    return File_Error::NONE;
}

File_Error delete_link(String_View path) noexcept {
    return posix::delete_file(path);
}

File_Error move_path(String_View from, String_View to) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path source      = to_native_path(from);
    const Native_Path destination = to_native_path(to);
    if (!native::rename_native_path(source.data, destination.data)) return last_error();
    return File_Error::NONE;
}

File_Error copy_file(String_View from, String_View to) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path source      = to_native_path(from);
    const Native_Path destination = to_native_path(to);

    const int input = ::open(source.data, O_RDONLY | O_CLOEXEC);
    if (input < 0) return last_error();
    const int output = ::open(destination.data, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (output < 0) {
        const File_Error error = last_error();
        ::close(input);
        return error;
    }
    const File_Error error = copy_descriptors(input, output);
    ::close(output);
    ::close(input);
    return error;
}

File_Error map_file(Mapped_File *mapped, String_View path) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);

    const int fd = ::open(native.data, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return last_error();

    struct stat status = {};
    if (::fstat(fd, &status) != 0) {
        const File_Error error = last_error();
        ::close(fd);
        return error;
    }
    if (status.st_size <= 0) {
        ::close(fd);
        return File_Error::NONE;
    }
    if (static_cast<u64>(status.st_size) > USIZE_MAX) {
        ::close(fd);
        return File_Error::UNKNOWN;
    }

    void *view = ::mmap(nullptr, static_cast<size_t>(status.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (view == MAP_FAILED) return last_error();

    mapped->data = static_cast<const char *>(view);
    mapped->size = static_cast<usize>(status.st_size);
    return File_Error::NONE;
}

void unmap_file(const Mapped_File &mapped) noexcept {
    ::munmap(const_cast<char *>(mapped.data), mapped.size);
}

File_Error make_directory(String_View path) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);
    if (::mkdir(native.data, 0755) == 0) return File_Error::NONE;
    return last_error();
}

File_Error delete_directory(String_View path) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);
    if (::rmdir(native.data) != 0) return last_error();
    return File_Error::NONE;
}

File_Error read_directory(String_View path, Directory_Callback callback, void *user) noexcept {
    NOSTD_ASSERT(callback != nullptr);
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);

    DIR *directory = ::opendir(native.data);
    if (directory == nullptr) return last_error();
    const int descriptor = ::dirfd(directory);

    File_Error error = File_Error::NONE;
    while (true) {
        errno = 0;
        dirent *entry = ::readdir(directory);
        if (entry == nullptr) {
            if (errno != 0) error = last_error();
            break;
        }

        const String_View name = static_cast<const char *>(entry->d_name);
        File_Type type         = File_Type::OTHER;
        switch (entry->d_type) {
            case DT_REG: type = File_Type::FILE; break;
            case DT_DIR: type = File_Type::DIRECTORY; break;
            case DT_LNK: type = File_Type::SYMLINK; break;
            case DT_UNKNOWN: type = File_Type::NONE; break;
            default: type = File_Type::OTHER; break;
        }
        if (type == File_Type::NONE) {
            struct stat status = {};
            if (::fstatat(descriptor, entry->d_name, &status, AT_SYMLINK_NOFOLLOW) == 0) {
                type = type_from_mode(status.st_mode);
            } else {
                type = File_Type::OTHER;
            }
        }

        callback(name, type, user);
    }

    ::closedir(directory);
    return error;
}

bool is_directory_target(String_View path) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);
    struct stat status = {};
    if (::stat(native.data, &status) != 0) return false;
    return S_ISDIR(status.st_mode);
}

File_Error get_absolute_path(String_View path, String *out, Allocator allocator) noexcept {
    if (is_absolute_path(path)) {
        init_with_allocator(out, allocator);
        append(out, path);
    } else {
        const File_Error error = posix::get_working_directory(out, allocator);
        if (error != File_Error::NONE) return error;
        append_path(out, path);
    }
    normalize_path(out);
    return File_Error::NONE;
}

File_Error get_working_directory(String *out, Allocator allocator) noexcept {
    init(out, 256, allocator);
    while (true) {
        if (::getcwd(out->data, out->capacity + 1) != nullptr) {
            out->size = cstring_length(out->data);
            return File_Error::NONE;
        }
        if (errno != ERANGE) {
            const File_Error error = last_error();
            destroy(out);
            return error;
        }
        reserve(out, out->capacity > 0 ? out->capacity * 2 : 256);
    }
}

File_Error set_working_directory(String_View path) noexcept {
    NOSTD_TEMPORARY_SCOPE();
    const Native_Path native = to_native_path(path);
    if (::chdir(native.data) != 0) return last_error();
    return File_Error::NONE;
}

namespace {

void destroy_snapshot(Hash_Table<String, File_Info> *files) noexcept {
    for (auto &entry : files->entries) {
        destroy(&entry.key);
    }
    destroy(files);
}

[[nodiscard]] File_Error snapshot(const File_Watch &watch, Hash_Table<String, File_Info> *files) noexcept {
    init(files, 0, watch.path.allocator);
    File_Error error = File_Error::NONE;
    auto visit = [&](const Directory_Entry &entry) noexcept {
        File_Info info;
        error = get_file_info(entry.path, &info);
        if (error != File_Error::NONE) return Visit_Result::STOP;
        add(files, create_string(entry.path, watch.path.allocator), info);
        return Visit_Result::CONTINUE;
    };
    const File_Error walk = visit_directory(watch.path, visit, {.recursive = watch.recursive});
    if (walk != File_Error::NONE) error = walk;
    if (error != File_Error::NONE) destroy_snapshot(files);
    return error;
}

#if NOSTD_OS_LINUX
[[nodiscard]] File_Error watch_directory(File_Watch_State *state, String_View path) noexcept {
    constexpr u32 MASK = IN_CREATE | IN_DELETE | IN_MODIFY | IN_ATTRIB | IN_MOVED_FROM | IN_MOVED_TO |
                         IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR | IN_DONT_FOLLOW;
    String name = create_string(path, state->paths.entries.allocator);
    const int id = ::inotify_add_watch(state->descriptor, name.data, MASK);
    if (id < 0) {
        const File_Error error = last_error();
        destroy(&name);
        return error;
    }
    String *previous = find(&state->paths, id);
    if (previous != nullptr) destroy(previous);
    set(&state->paths, id, name);
    return File_Error::NONE;
}

[[nodiscard]] File_Error watch_tree(File_Watch *watch, String_View path) noexcept {
    File_Error error = watch_directory(watch->state, path);
    if (error != File_Error::NONE || !watch->recursive) return error;
    auto visit = [&](const Directory_Entry &entry) noexcept {
        if (entry.type != File_Type::DIRECTORY) return Visit_Result::CONTINUE;
        error = watch_directory(watch->state, entry.path);
        return error == File_Error::NONE ? Visit_Result::CONTINUE : Visit_Result::STOP;
    };
    const File_Error walk = visit_directory(path, visit, {.recursive = true});
    return walk == File_Error::NONE ? error : walk;
}

void unwatch_tree(File_Watch_State *state, String_View path) noexcept {
    usize index = 0;
    while (index < state->paths.entries.size) {
        auto *entry = &state->paths.entries[index];
        const String_View candidate = entry->value;
        if (candidate == path || (candidate.size > path.size && candidate[path.size] == '/' &&
                begins_with(candidate, path))) {
            const int id = entry->key;
            ::inotify_rm_watch(state->descriptor, id);
            destroy(&entry->value);
            (void)remove(&state->paths, id);
        } else {
            index += 1;
        }
    }
}

File_Error poll_inotify(File_Watch *watch, File_Change_Callback callback, void *user) noexcept {
    auto *state = watch->state;
    alignas(inotify_event) u8 buffer[16384];
    ssize bytes = 0;
    do {
        bytes = ::read(state->descriptor, buffer, sizeof(buffer));
    } while (bytes < 0 && errno == EINTR);
    if (bytes < 0) return errno == EAGAIN ? File_Error::NONE : last_error();

    String path;
    init_with_allocator(&path, watch->path.allocator);
    defer { destroy(&path); };
    usize offset = 0;
    while (offset < static_cast<usize>(bytes)) {
        const auto *event = reinterpret_cast<const inotify_event *>(buffer + offset);
        offset += sizeof(inotify_event) + event->len;
        if (event->mask & IN_Q_OVERFLOW) {
            callback({watch->path, File_Change_Event::RESCAN}, user);
            File_Watch replacement{.path = watch->path, .recursive = watch->recursive};
            const File_Error error = start_watch(&replacement);
            if (error != File_Error::NONE) return error;
            stop_watch(watch);
            watch->state = replacement.state;
            return File_Error::NONE;
        }
        const String *parent = find(state->paths, event->wd);
        if (parent == nullptr || (event->mask & IN_IGNORED)) continue;
        if (event->len == 0) {
            if (*parent == watch->path && (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT))) {
                return File_Error::NOT_FOUND;
            }
            continue;
        }

        clear(&path);
        append(&path, *parent);
        if (path[path.size - 1] != '/') append(&path, '/');
        append(&path, event->name);
        File_Change_Event kind = File_Change_Event::MODIFIED;
        if (event->mask & IN_CREATE)          kind = File_Change_Event::ADDED;
        else if (event->mask & IN_DELETE)     kind = File_Change_Event::REMOVED;
        else if (event->mask & IN_MOVED_FROM) kind = File_Change_Event::MOVED_FROM;
        else if (event->mask & IN_MOVED_TO)   kind = File_Change_Event::MOVED_TO;
        callback({path, kind}, user);

        if (!watch->recursive || !(event->mask & IN_ISDIR)) continue;
        if (event->mask & (IN_MOVED_FROM | IN_DELETE)) {
            unwatch_tree(state, path);
        } else if (event->mask & (IN_MOVED_TO | IN_CREATE)) {
            const File_Error error = watch_tree(watch, path);
            if (error == File_Error::NOT_FOUND) continue;
            if (error != File_Error::NONE) return error;
            // Children may have appeared before their watches were installed.
            callback({path, File_Change_Event::RESCAN}, user);
        }
    }
    return File_Error::NONE;
}

#endif

} // namespace

File_Error start_watch(File_Watch *watch) noexcept {
    watch->state = allocate_array<File_Watch_State>(watch->path.allocator, 1);
    if (watch->state == nullptr) [[unlikely]] {
        NOSTD_PANIC("File watcher allocation failed!");
        return File_Error::NO_SPACE;
    }

#if NOSTD_OS_LINUX
    // WSL 9P mounts accept inotify watches but may never deliver events.
    struct statfs filesystem = {};
    if (::statfs(watch->path.data, &filesystem) != 0 || filesystem.f_type != V9FS_MAGIC) {
        const int descriptor = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (descriptor < 0) {
            const File_Error error = last_error();
            free(watch->path.allocator, watch->state);
            watch->state = nullptr;
            return error;
        }
        watch->state->descriptor = descriptor;
        init(&watch->state->paths, 0, watch->path.allocator);
        const File_Error error = watch_tree(watch, watch->path);
        if (error != File_Error::NONE) stop_watch(watch);
        return error;
    }
    watch->state->descriptor = -1;
#endif
    const File_Error error = snapshot(*watch, &watch->state->files);
    if (error != File_Error::NONE) {
        free(watch->path.allocator, watch->state);
        watch->state = nullptr;
    }
    return error;
}

void stop_watch(File_Watch *watch) noexcept {
#if NOSTD_OS_LINUX
    if (watch->state->descriptor >= 0) {
        ::close(watch->state->descriptor);
        for (auto &entry : watch->state->paths.entries) {
            destroy(&entry.value);
        }
        destroy(&watch->state->paths);
    }
#endif
    destroy_snapshot(&watch->state->files);
    free(watch->path.allocator, watch->state);
    watch->state = nullptr;
}

File_Error poll_watch(File_Watch *watch, File_Change_Callback callback, void *user) noexcept {
#if NOSTD_OS_LINUX
    if (watch->state->descriptor >= 0) return poll_inotify(watch, callback, user);
#endif
    Hash_Table<String, File_Info> files;
    const File_Error error = snapshot(*watch, &files);
    if (error != File_Error::NONE) return error;
    auto *previous = &watch->state->files;
    for (const auto &entry : previous->entries) {
        if (!contains(files, entry.key)) callback({entry.key, File_Change_Event::REMOVED}, user);
    }
    for (const auto &entry : files.entries) {
        const File_Info *old = find(*previous, entry.key);
        if (old == nullptr) {
            callback({entry.key, File_Change_Event::ADDED}, user);
        } else if (old->type != entry.value.type || old->size != entry.value.size ||
                old->modification_time != entry.value.modification_time) {
            callback({entry.key, File_Change_Event::MODIFIED}, user);
        }
    }
    destroy_snapshot(previous);
    *previous = files;
    return File_Error::NONE;
}

} // namespace nostd::posix
