# nostd

A collection of useful functionality for C++ inspired by Jai programming language and it's modules.

## Runtime dependencies

`nostd` is a hosted C++23 library. It uses C99 as the portable baseline and uses libc, libm, and compiler runtime support where possible.
It uses Win32 APIs on Windows, POSIX and Linux APIs through `libc` on Linux, and the system `libSystem` on macOS.

The `nostd` and `nostd_tests` targets build without the C++ standard library.
On Linux, linking `nostd::nostd` also links libm for callers of the inline math functions.

## Unity builds

Configure with `-DNOSTD_UNITY_BUILD=ON` (default if used as a dependency) to compile the library in groups.
