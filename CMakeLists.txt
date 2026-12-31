cmake_minimum_required(VERSION 3.20)
project(MiniArchiveManager VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

add_library(marc_core
    src/core/archive.cpp
    src/core/compression.cpp
    src/core/huffman.cpp
    src/core/lz77.cpp
)
target_include_directories(marc_core PUBLIC src)
target_compile_options(marc_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(marc src/main.cpp)
target_link_libraries(marc PRIVATE marc_core)
target_compile_options(marc PRIVATE -Wall -Wextra -Wpedantic)

add_executable(marc_bench tools/benchmark.cpp)
target_link_libraries(marc_bench PRIVATE marc_core)
target_compile_options(marc_bench PRIVATE -Wall -Wextra -Wpedantic)

if(BUILD_TESTING)
    add_executable(compression_tests tests/compression_tests.cpp)
    target_link_libraries(compression_tests PRIVATE marc_core)
    add_test(NAME compression COMMAND compression_tests)
    add_executable(archive_tests tests/archive_tests.cpp)
    target_link_libraries(archive_tests PRIVATE marc_core)
    add_test(NAME archive COMMAND archive_tests)
    add_test(NAME cli COMMAND ${CMAKE_COMMAND} -DMARC=$<TARGET_FILE:marc>
             -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.cmake)
endif()
