cmake_minimum_required(VERSION 3.20)
project(MiniArchiveManager VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(MARC_BUILD_GUI "Build the Qt Widgets application" ON)

include(CTest)

add_library(marc_core
    src/core/archive.cpp
    src/core/compression.cpp
    src/core/huffman.cpp
    src/core/lz77.cpp
)
target_include_directories(marc_core PUBLIC src)
target_compile_options(marc_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(marc_bench tools/benchmark.cpp)
target_link_libraries(marc_bench PRIVATE marc_core)
target_compile_options(marc_bench PRIVATE -Wall -Wextra -Wpedantic)

if(MARC_BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    add_library(marc_visualization
        src/visualization/replay.cpp
        src/visualization/step_controls.cpp
        src/visualization/lz77_view.cpp
        src/visualization/huffman_view.cpp
    )
    target_link_libraries(marc_visualization PUBLIC marc_core Qt6::Widgets)
    target_compile_options(marc_visualization PRIVATE -Wall -Wextra -Wpedantic)
    add_library(marc_gui src/gui/main_window.cpp src/gui/inspector.cpp)
    target_link_libraries(marc_gui PUBLIC marc_visualization)
    target_compile_options(marc_gui PRIVATE -Wall -Wextra -Wpedantic)
    add_executable(mini_archive_manager src/main.cpp)
    target_link_libraries(mini_archive_manager PRIVATE marc_gui)
endif()

if(BUILD_TESTING)
    add_executable(compression_tests tests/compression_tests.cpp)
    target_link_libraries(compression_tests PRIVATE marc_core)
    add_test(NAME compression COMMAND compression_tests)
    add_executable(archive_tests tests/archive_tests.cpp)
    target_link_libraries(archive_tests PRIVATE marc_core)
    add_test(NAME archive COMMAND archive_tests)
    if(MARC_BUILD_GUI)
        find_package(Qt6 REQUIRED COMPONENTS Test)
        add_executable(gui_tests tests/gui_tests.cpp)
        target_link_libraries(gui_tests PRIVATE marc_gui Qt6::Test)
        add_test(NAME desktop COMMAND gui_tests)
        add_test(NAME desktop_dark COMMAND gui_tests --dark)
        set_tests_properties(desktop desktop_dark PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    endif()
endif()
