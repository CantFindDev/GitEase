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

# Newer macOS SDKs no longer ship AGL, but Qt 6.8's FindWrapOpenGL still links it when the running
# system has it, which fails at link time. Qt's module skips itself if this target already exists.
if(APPLE AND NOT TARGET WrapOpenGL::WrapOpenGL)
    set(gitease_sdk "${CMAKE_OSX_SYSROOT}")
    if(NOT IS_DIRECTORY "${gitease_sdk}") # CMake 4 leaves it empty: ask Xcode for the default SDK
        execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE gitease_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    if(IS_DIRECTORY "${gitease_sdk}" AND NOT EXISTS "${gitease_sdk}/System/Library/Frameworks/AGL.framework")
        add_library(WrapOpenGL::WrapOpenGL INTERFACE IMPORTED)
        target_link_libraries(WrapOpenGL::WrapOpenGL INTERFACE "-framework OpenGL")
    endif()
endif()

# Multimedia plays videos in the preview; Quick, QuickWidgets and Quick3D draw 3D models there.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network Svg Test
             Multimedia MultimediaWidgets Quick QuickWidgets Quick3D Quick3DAssetImport
             Quick3DAssetUtils Quick3DUtils Quick3DRuntimeRender QuickTimeline)
qt_standard_project_setup()

# Put every executable in one folder so they share one copy of the deployed Qt runtime on Windows.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(cmake/CompilerWarnings.cmake)
include(cmake/WindowsDeploy.cmake)
include(cmake/BundledRuntime.cmake)
include(cmake/Resources.cmake)
include(cmake/AppIcons.cmake)
include(cmake/MacSigning.cmake)
include(cmake/KSyntaxHighlighting.cmake)

add_subdirectory(src)

if(GITEASE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
