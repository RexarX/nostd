#include <nostd/platform.hpp>

#include "../src/stack_trace.cpp"

#if NOSTD_OS_WINDOWS
#include "../src/windows/stack_trace.cpp"
#elif NOSTD_OS_POSIX
#include "../src/posix/stack_trace.cpp"
#endif
