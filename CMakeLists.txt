cmake_minimum_required(VERSION 3.20)
project(MazeLab LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "The EasyX interface requires Windows.")
endif()

find_path(EASYX_INCLUDE_DIR easyx.h REQUIRED)
find_library(EASYX_LIBRARY NAMES easyxw EasyXw REQUIRED)
enable_language(RC)

set(MAZE_SOURCES src/app_control.c src/maze_generation.c src/maze_files.c src/path_search.c
    src/benchmark.c src/acceptance.c src/maze_view.c src/easyx_bridge.cpp assets/maze_art.rc)
set(MAZE_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
if(MINGW AND CMAKE_CURRENT_SOURCE_DIR MATCHES "[^ -~]")
    if(CMAKE_CURRENT_BINARY_DIR MATCHES "[^ -~]")
        message(FATAL_ERROR "Use -B with an ASCII-only build path for MinGW, e.g. $ENV{TEMP}/MazeBuild.")
    endif()
    # MinGW Makefiles can misdecode absolute source paths containing Chinese.
    # Configure explicitly so Make never invokes CMake with that path itself.
    set(CMAKE_SUPPRESS_REGENERATION ON)
    set(MAZE_BUILD_SOURCES)
    set(MAZE_SOURCE_ROOT "${CMAKE_CURRENT_BINARY_DIR}/sources")
    foreach(file IN LISTS MAZE_SOURCES ITEMS src/app.h src/maze.h src/easyx_bridge.h
            src/maze_art.h assets/maze-banner.bmp)
        configure_file("${file}" "${CMAKE_CURRENT_BINARY_DIR}/sources/${file}" COPYONLY)
    endforeach()
    foreach(file IN LISTS MAZE_SOURCES)
        list(APPEND MAZE_BUILD_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/sources/${file}")
    endforeach()
    set(MAZE_SOURCES ${MAZE_BUILD_SOURCES})
endif()

add_executable(Maze ${MAZE_SOURCES})
set_source_files_properties("${MAZE_SOURCE_ROOT}/assets/maze_art.rc" PROPERTIES
    OBJECT_DEPENDS "${MAZE_SOURCE_ROOT}/assets/maze-banner.bmp")
set_target_properties(Maze PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES)
target_compile_definitions(Maze PRIVATE UNICODE _UNICODE NOMINMAX)
target_include_directories(Maze PRIVATE "${EASYX_INCLUDE_DIR}" "${MAZE_SOURCE_ROOT}/src" "${MAZE_SOURCE_ROOT}/assets")
target_link_libraries(Maze PRIVATE "${EASYX_LIBRARY}" comdlg32 gdi32 gdiplus msimg32 winmm)

# Each recursive backtracking frame may correspond to one of the 10,000 cells.
if(MSVC)
    target_compile_options(Maze PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:/W4;/utf-8>")
    target_compile_definitions(Maze PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_options(Maze PRIVATE /STACK:8388608)
else()
    target_compile_options(Maze PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wpedantic>")
    target_link_options(Maze PRIVATE -static -static-libgcc -static-libstdc++ -Wl,--stack,8388608)
endif()
