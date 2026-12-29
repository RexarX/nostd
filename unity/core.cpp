#include <nostd/platform.hpp>

#include "../src/args.cpp"
#include "../src/assert.cpp"
#include "../src/format.cpp"
#include "../src/panic.cpp"
#include "../src/print.cpp"
#include "../src/random.cpp"

#if NOSTD_OS_WINDOWS
#include "../src/windows.cpp"
#elif NOSTD_OS_POSIX
#include "../src/posix.cpp"
#if NOSTD_OS_LINUX
#include "../src/linux.cpp"
#elif NOSTD_OS_MACOS
#include "../src/macos.cpp"
#endif
#endif
