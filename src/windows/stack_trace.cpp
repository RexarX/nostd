#include <nostd/stack_trace.hpp>

#include <nostd/hash.hpp>
#include <nostd/panic.hpp>
#include <nostd/spin_lock.hpp>
#include <nostd/types.hpp>
#include <nostd/windows.hpp>
#include <nostd/mem/common.hpp>
#include <nostd/mem/temporary_storage.hpp>

#if NOSTD_OS_WINDOWS

#include "../windows_api.hpp"

#ifdef _MSC_VER
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "ntdll.lib")
#endif

namespace nostd {

namespace {

Spin_Lock g_symbol_lock;
// Read and written only while g_symbol_lock is held.
bool g_symbols_ready = false;

[[nodiscard]] String_View copy_temporary(const char *text) noexcept {
    if (text == nullptr || text[0] == '\0') return {};

    usize size = 0;
    while (text[size] != '\0') {
        size += 1;
    }

    char *buffer = static_cast<char *>(allocate_temporary(size + 1));
    if (buffer == nullptr) [[unlikely]] {
        NOSTD_PANIC("Temporary allocation failed!");
    }
    copy_memory(buffer, text, size);
    buffer[size] = '\0';
    return create_string_view(buffer, size);
}

[[nodiscard]] String_View module_tail(String_View path) noexcept {
    usize split = path.size;
    for (usize index = 0; index < path.size; index += 1) {
        if (path.data[index] == '\\' || path.data[index] == '/') split = index;
    }
    if (split == path.size || split + 1 >= path.size) return path;
    return slice(path, split + 1);
}

void ensure_symbols() noexcept {
    if (g_symbols_ready) return;
    ::SymSetOptions(windows::SYMOPT_UNDNAME | windows::SYMOPT_DEFERRED_LOADS | windows::SYMOPT_LOAD_LINES);
    g_symbols_ready = ::SymInitialize(::GetCurrentProcess(), nullptr, 1) != 0;
}

} // namespace

Stack_Trace capture_stack_trace(u32 skip) noexcept {
    Stack_Trace trace;
    trace.count = ::RtlCaptureStackBackTrace(skip + 1, STACK_TRACE_MAX_FRAMES, trace.frames, nullptr);
    u64 mixed   = FNV_64_OFFSET_BIAS;
    for (void *frame : trace) {
        mixed = fnv1a_hash(static_cast<u64>(reinterpret_cast<uptr>(frame)), mixed);
    }
    trace.hash = trace.count == 0 ? 0 : mixed;
    return trace;
}

Stack_Frame_Info describe_stack_frame(void *address) noexcept {
    Stack_Frame_Info info;
    if (address == nullptr) return info;

    lock(&g_symbol_lock);
    ensure_symbols();

    if (g_symbols_ready) {
        const auto process = ::GetCurrentProcess();
        const u64 pc       = reinterpret_cast<u64>(address);
        alignas(windows::Symbol_Info) u8 storage[sizeof(windows::Symbol_Info) + 256] = {};
        auto *symbol = reinterpret_cast<windows::Symbol_Info *>(storage);
        symbol->struct_size     = sizeof(*symbol);
        symbol->max_name_length = 256;
        u64 displacement = 0;
        if (::SymFromAddr(process, pc, &displacement, symbol)) {
            info.function = copy_temporary(symbol->name);
            info.offset   = static_cast<usize>(displacement);
        }

        windows::Line_Info line;
        line.struct_size = sizeof(line);
        windows::Dword line_offset = 0;
        if (::SymGetLineFromAddr64(process, pc, &line_offset, &line)) {
            info.file = copy_temporary(line.file_name);
            info.line = line.line_number;
        }
    }

    windows::Handle module = nullptr;
    constexpr auto FLAGS = windows::GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           windows::GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    if (::GetModuleHandleExA(FLAGS, static_cast<const char *>(address), &module)) {
        char path[1024] = {};
        const auto length = ::GetModuleFileNameA(module, path, sizeof(path));
        if (length > 0 && length < sizeof(path)) {
            info.module = module_tail(copy_temporary(path));
        }
    }

    unlock(&g_symbol_lock);
    return info;
}

} // namespace nostd

#endif
