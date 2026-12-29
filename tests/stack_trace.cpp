#include <nostd/stack_trace.hpp>

#include <nostd/format.hpp>
#include <nostd/platform.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>

#include "check.hpp"

using namespace nostd;

void test_stack_trace() {
    const Stack_Trace trace = capture_stack_trace();
    CHECK(trace.count > 0);
    CHECK(trace.frames[0] != nullptr);
    CHECK(trace.hash != 0);

    u32 seen = 0;
    for (void *frame : trace) {
        CHECK(frame != nullptr);
        seen += 1;
    }
    CHECK(seen == trace.count);

    CHECK(contains(trace, trace.frames[0]));
    CHECK(count(trace, trace.frames[0]) > 0);
    CHECK(count(trace, nullptr) == 0);

#if NOSTD_OS_WINDOWS
    const Stack_Frame_Info info = describe_stack_frame(trace.frames[0]);
    CHECK(info.module.size > 0);
    CHECK(info.function.data != nullptr || info.offset == 0);
#endif

    String text = to_string(trace);
    defer { destroy(&text); };
    CHECK(text.size > 0);
    CHECK(text.data[0] == ' ');

    auto formatted = format("%", trace);
    defer { destroy(&formatted); };
    CHECK(formatted.error == Format_Error::NONE);
    CHECK(to_string_view(formatted) == text);

    Stack_Trace empty;
    String blank = to_string(empty);
    defer { destroy(&blank); };
    CHECK(blank == "(empty stack)\n");
    CHECK(begin(empty) == end(empty));

    CHECK(!contains(empty, trace.frames[0]) && count(empty, trace.frames[0]) == 0);

    const Stack_Trace skipped = capture_stack_trace(64);
    CHECK(skipped.count <= trace.count);
}
