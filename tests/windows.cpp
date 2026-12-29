#include <nostd/native.hpp>
#include <nostd/string_view.hpp>
#include <nostd/time.hpp>
#include <nostd/mem/temporary_storage.hpp>

#include "check.hpp"

#if NOSTD_OS_WINDOWS
#include <nostd/windows.hpp>
static_assert(nostd::windows::MAX_COMMAND_LINE_UNITS == 32767);
constexpr auto BROKEN_PIPE_CODE = nostd::windows::ERROR_BROKEN_PIPE;
#ifdef _WINDOWS_
#error nostd Windows headers must not include the Windows SDK
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#include <stddef.h>

#include "../src/windows_api.hpp"
#endif

using namespace nostd;

#if NOSTD_OS_WINDOWS

static_assert(BROKEN_PIPE_CODE == ERROR_BROKEN_PIPE);
static_assert(sizeof(windows::Symbol_Info) == sizeof(SYMBOL_INFO));
static_assert(alignof(windows::Symbol_Info) == alignof(SYMBOL_INFO));
static_assert(offsetof(windows::Symbol_Info, max_name_length) == offsetof(SYMBOL_INFO, MaxNameLen));
static_assert(offsetof(windows::Symbol_Info, name) == offsetof(SYMBOL_INFO, Name));
static_assert(sizeof(windows::Line_Info) == sizeof(IMAGEHLP_LINE64));
static_assert(alignof(windows::Line_Info) == alignof(IMAGEHLP_LINE64));
static_assert(offsetof(windows::Line_Info, line_number) == offsetof(IMAGEHLP_LINE64, LineNumber));
static_assert(offsetof(windows::Line_Info, file_name) == offsetof(IMAGEHLP_LINE64, FileName));
static_assert(sizeof(windows::Startup_Info) == sizeof(STARTUPINFOW));
static_assert(sizeof(windows::Startup_Info_Ex) == sizeof(STARTUPINFOEXW));
static_assert(sizeof(windows::Job_Limits) == sizeof(JOBOBJECT_EXTENDED_LIMIT_INFORMATION));
static_assert(offsetof(windows::Job_Limits, flags) == offsetof(JOBOBJECT_BASIC_LIMIT_INFORMATION, LimitFlags));
static_assert(alignof(windows::Startup_Info) == alignof(STARTUPINFOW));
static_assert(offsetof(windows::Startup_Info, flags) == offsetof(STARTUPINFOW, dwFlags));
static_assert(offsetof(windows::Startup_Info, standard_input) == offsetof(STARTUPINFOW, hStdInput));
static_assert(sizeof(windows::Process_Information) == sizeof(PROCESS_INFORMATION));
static_assert(alignof(windows::Process_Information) == alignof(PROCESS_INFORMATION));
static_assert(offsetof(windows::Process_Information, thread) == offsetof(PROCESS_INFORMATION, hThread));
static_assert(offsetof(windows::Process_Information, process_id) == offsetof(PROCESS_INFORMATION, dwProcessId));

static_assert(system_time_from_file_time(11644473600ull * 10000000ull).nanoseconds == 0);
static_assert(system_time_from_file_time(11644473600ull * 10000000ull + 1).nanoseconds == 100);

#endif

void test_windows() {
#if NOSTD_OS_WINDOWS
    NOSTD_TEMPORARY_SCOPE();

    const windows::Native_Path short_path = windows::to_native_path("a");
    CHECK(short_path.size == 1);
    CHECK(short_path.data[0] == 'a');
    CHECK(short_path.data[1] == 0);

    char letters[windows::LONG_PATH] = {};
    for (usize index = 0; index < windows::LONG_PATH; index += 1) {
        letters[index] = 'a';
    }
    const windows::Native_Path long_path =
            windows::to_native_path(create_string_view(letters, windows::LONG_PATH));
    CHECK(long_path.size >= 4);
    CHECK(long_path.data[0] == '\\');
    CHECK(long_path.data[1] == '\\');
    CHECK(long_path.data[2] == '?');
    CHECK(long_path.data[3] == '\\');

    const wchar units[]       = {0x0444, 0x0430, 0x0439, 0x043B};
    const String_View decoded = windows::utf16_to_utf8(units, 4);
    CHECK(decoded == "\xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB");
#endif
}
