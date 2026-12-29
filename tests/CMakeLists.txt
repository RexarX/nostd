set(NOSTD_TESTS
    mem/aligned_alloc.cpp
    mem/allocator.cpp
    mem/arena.cpp
    mem/bump.cpp
    mem/common.cpp
    mem/flat_pool.cpp
    mem/memory_debugger.cpp
    mem/offset.cpp
    mem/temporary_storage.cpp
    mem/virtual_memory.cpp
    algorithm.cpp
    any.cpp
    args.cpp
    array.cpp
    assert.cpp
    atomic.cpp
    binary_tree.cpp
    bit.cpp
    bit_set.cpp
    bucket_array.cpp
    chars.cpp
    check.hpp
    checked.cpp
    concurrent_queue.hpp
    defer.cpp
    dequeue.cpp
    filesystem.cpp
    format.cpp
    hash.cpp
    hash_set.cpp
    hash_table.cpp
    heap.cpp
    io.cpp
    linked_list.cpp
    main.cpp
    math.cpp
    meta.cpp
    mpmc_queue.cpp
    panic.cpp
    parse.cpp
    posix.cpp
    print.cpp
    process.cpp
    queue.cpp
    random.cpp
    red_black_tree.cpp
    relative_pointer.cpp
    slice.cpp
    sleep.cpp
    sort.cpp
    sort_random.hpp
    sort_scalar.cpp
    source_code_location.cpp
    spin_lock.cpp
    spsc_queue.cpp
    stack.cpp
    stack_trace.cpp
    string.cpp
    string_view.cpp
    sync.cpp
    thread.cpp
    thread_pool.cpp
    time.cpp
    type_info.cpp
    types.cpp
    unicode.cpp
    windows.cpp
)

add_executable(nostd_tests ${NOSTD_TESTS})
target_link_libraries(nostd_tests PRIVATE nostd::nostd)
nostd_set_private_compile_options(nostd_tests)
nostd_disable_cxx_stdlib(nostd_tests)
set_target_properties(nostd_tests PROPERTIES
    UNITY_BUILD OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/tests"
)
add_test(NAME nostd_tests COMMAND nostd_tests)
set_tests_properties(nostd_tests PROPERTIES TIMEOUT 120)

source_group(TREE ${PROJECT_SOURCE_DIR} FILES ${NOSTD_TESTS})
