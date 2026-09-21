cmake_minimum_required(VERSION 3.25)

# The single source of truth for the application version.
project(GitEase
    VERSION 0.1.0
    DESCRIPTION "A Git client for non-programmers"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GITEASE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(GITEASE_BUILD_TESTS "Build the unit tests" ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network Svg Test)
qt_standard_project_setup()

# Put every executable in one folder so they share one copy of the deployed Qt runtime on Windows.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(cmake/CompilerWarnings.cmake)
include(cmake/WindowsDeploy.cmake)
include(cmake/BundledRuntime.cmake)
include(cmake/Resources.cmake)

add_subdirectory(src)

if(GITEASE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
