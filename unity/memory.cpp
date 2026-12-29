#include <nostd/platform.hpp>

#include "../src/mem/aligned_alloc.cpp"
#include "../src/mem/allocator.cpp"
#include "../src/mem/arena.cpp"
#include "../src/mem/bump.cpp"
#include "../src/mem/flat_pool.cpp"
#include "../src/mem/memory_debugger.cpp"
#include "../src/mem/offset.cpp"
#include "../src/mem/temporary_storage.cpp"

#if NOSTD_OS_WINDOWS
#include "../src/windows/virtual_memory.cpp"
#elif NOSTD_OS_POSIX
#include "../src/posix/virtual_memory.cpp"
#endif
