cmake_minimum_required(VERSION 3.20)
project(raven_orderbook LANGUAGES CXX)

option(ORDERBOOK_BUILD_TESTS "Build the order book tests" ON)
option(ORDERBOOK_BUILD_BENCHMARKS "Build the order book benchmarks" ON)

set(CMAKE_CXX_EXTENSIONS OFF)

set(ORDERBOOK_SOURCES
    src/map_book.cpp
    src/flat_book.cpp
    src/btree_book.cpp
)

add_library(orderbook STATIC ${ORDERBOOK_SOURCES})

target_include_directories(orderbook PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(orderbook PUBLIC cxx_std_20)

include(FetchContent)

set(TLX_BUILD_TESTS OFF CACHE BOOL "Build TLX tests")

FetchContent_Declare(
    tlx
    GIT_REPOSITORY https://github.com/tlx/tlx.git
    GIT_TAG v0.6.1
    GIT_SHALLOW TRUE
)

function(add_orderbook_tlx)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    FetchContent_MakeAvailable(tlx)
    FetchContent_GetProperties(tlx SOURCE_DIR tlx_source_dir)

    # In TLX v0.6.1, std::swap copies the underlying BTree.
    # BTree::swap exchanges ownership of the existing nodes.
    set(tlx_map_header "${tlx_source_dir}/tlx/container/btree_map.hpp")
    file(READ "${tlx_map_header}" tlx_map_source)
    set(old_swap "std::swap(tree_, from.tree_);")
    set(new_swap "tree_.swap(from.tree_);")
    string(FIND "${tlx_map_source}" "${old_swap}" old_swap_pos)
    string(FIND "${tlx_map_source}" "${new_swap}" new_swap_pos)

    if(NOT old_swap_pos EQUAL -1)
        string(REPLACE "${old_swap}" "${new_swap}" tlx_map_source "${tlx_map_source}")
        file(WRITE "${tlx_map_header}" "${tlx_map_source}")
    elseif(new_swap_pos EQUAL -1)
        message(FATAL_ERROR "Could not apply the TLX v0.6.1 btree_map swap fix")
    endif()
endfunction()

add_orderbook_tlx()
target_link_libraries(orderbook PUBLIC tlx)

option(ORDERBOOK_BUILD_DEMO "Build the live order book demo worker" OFF)

if (ORDERBOOK_BUILD_DEMO)
    add_executable(raven_book_worker demo/book_worker.cpp)
    target_link_libraries(raven_book_worker PRIVATE orderbook)
endif()

if (ORDERBOOK_BUILD_TESTS)
    enable_testing()

    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(googletest)

    add_executable(contract_tests tests/contract_tests.cpp)
    target_link_libraries(contract_tests PRIVATE orderbook GTest::gtest_main)

    include(GoogleTest)
    gtest_discover_tests(contract_tests)
endif()

if(ORDERBOOK_BUILD_BENCHMARKS)
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        googlebenchmark
        GIT_REPOSITORY https://github.com/google/benchmark.git
        GIT_TAG v1.9.4
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(googlebenchmark)

    add_executable(bench_ops benchmarks/bench_ops.cpp)
    target_link_libraries(bench_ops PRIVATE orderbook benchmark::benchmark_main)

    add_executable(bench_memory benchmarks/bench_memory.cpp ${ORDERBOOK_SOURCES})
    target_include_directories(bench_memory PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(bench_memory PRIVATE cxx_std_20)
    target_compile_definitions(bench_memory PRIVATE ORDERBOOK_TRACK_ALLOCATIONS)
    target_link_libraries(bench_memory PRIVATE tlx)
endif()
