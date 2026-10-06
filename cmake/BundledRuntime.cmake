# gitease_bundle_runtime(<target>)
# Copies the Git and Git LFS that GitEase ships with next to the built program, so running it from
# the build folder behaves exactly like an installed copy: nothing to install, nothing on PATH.
#
# The binaries are not in the repository. Fetch them first (once):
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\fetch-runtime.ps1
# Without them this does nothing at all, and GitEase falls back to the Git on the computer.
#
# GITEASE_BUNDLE_RUNTIME=OFF turns the copying off even when the folder is there.

option(GITEASE_BUNDLE_RUNTIME "Copy the bundled Git and Git LFS next to the program" ON)

function(gitease_runtime_platform out)
    if(WIN32)
        set(${out} "windows-x64" PARENT_SCOPE)
    elseif(APPLE)
        # A universal app (both chips, the release build) needs the universal Git LFS.
        if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64" AND CMAKE_OSX_ARCHITECTURES MATCHES "x86_64")
            set(${out} "macos-universal" PARENT_SCOPE)
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
            set(${out} "macos-arm64" PARENT_SCOPE)
        else()
            set(${out} "macos-x64" PARENT_SCOPE)
        endif()
    else()
        set(${out} "linux-x64" PARENT_SCOPE)
    endif()
endfunction()

function(gitease_bundle_runtime target)
    if(NOT GITEASE_BUNDLE_RUNTIME)
        return()
    endif()
    gitease_runtime_platform(platform)
    set(source "${CMAKE_SOURCE_DIR}/third_party/runtime/${platform}")
    if(NOT IS_DIRECTORY "${source}")
        message(STATUS "No bundled Git for ${platform} (run tools/fetch-runtime.ps1 or tools/fetch-runtime.sh ${platform} to add one)")
        return()
    endif()

    # In a macOS bundle the tools belong inside Contents/Resources, everywhere else beside the program.
    if(APPLE)
        set(destination "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/runtime")
    else()
        set(destination "$<TARGET_FILE_DIR:${target}>/runtime")
    endif()

    # copy_directory_if_different keeps rebuilds quick, but it is only in CMake 3.26 and later.
    if(CMAKE_VERSION VERSION_LESS "3.26")
        set(copy_command "copy_directory")
    else()
        set(copy_command "copy_directory_if_different")
    endif()

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E ${copy_command} "${source}" "${destination}"
        COMMENT "Copying the bundled Git and Git LFS next to $<TARGET_FILE_NAME:${target}>"
        VERBATIM)
endfunction()
