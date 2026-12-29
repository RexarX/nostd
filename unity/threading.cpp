#include <nostd/platform.hpp>

#include "../src/mpmc_queue.cpp"
#include "../src/sleep.cpp"
#include "../src/spin_lock.cpp"
#include "../src/spsc_queue.cpp"
#include "../src/thread_pool.cpp"

#if NOSTD_OS_WINDOWS
#include "../src/windows/sleep.cpp"
#include "../src/windows/sync.cpp"
#include "../src/windows/thread.cpp"
#include "../src/windows/time.cpp"
#elif NOSTD_OS_POSIX
#include "../src/posix/sleep.cpp"
#include "../src/posix/sync.cpp"
#include "../src/posix/thread.cpp"
#include "../src/posix/time.cpp"
#endif
