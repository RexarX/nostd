#include <nostd/platform.hpp>

#include "../src/filesystem.cpp"
#include "../src/process.cpp"

#if NOSTD_OS_WINDOWS
#include "../src/windows/filesystem.cpp"
#include "../src/windows/io.cpp"
#include "../src/windows/process.cpp"
#elif NOSTD_OS_POSIX
#include "../src/posix/filesystem.cpp"
#include "../src/posix/io.cpp"
#include "../src/posix/process.cpp"
#endif
