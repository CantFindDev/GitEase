# gitease_copy_resources(<target>)
# Copies resources/ (i18n, themes, icons, host rules) next to the built program, so running it from
# the build folder behaves like an installed copy. Debug builds read the source tree instead, via
# GITEASE_SOURCE_RESOURCE_DIR below, so editing a file and saving it is enough to see the change.

function(gitease_copy_resources target)
    set(source "${CMAKE_SOURCE_DIR}/resources")
    if(NOT IS_DIRECTORY "${source}")
        message(STATUS "No resources/ folder to copy")
        return()
    endif()

    # In a macOS bundle the files belong inside Contents/Resources, everywhere else beside the program
    # (test programs are plain executables on macOS too).
    get_target_property(is_bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND is_bundle)
        set(destination "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/resources")
    else()
        set(destination "$<TARGET_FILE_DIR:${target}>/resources")
    endif()

    # copy_directory_if_different keeps rebuilds quick, but it is only in CMake 3.26 and later.
    if(CMAKE_VERSION VERSION_LESS "3.26")
        set(copy_command "copy_directory")
    else()
        set(copy_command "copy_directory_if_different")
    endif()

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E ${copy_command} "${source}" "${destination}"
        COMMENT "Copying resources next to $<TARGET_FILE_NAME:${target}>"
        VERBATIM)
endfunction()

# gitease_use_source_resources(<target>)
# Points a Debug build at resources/ in the source tree, which is what makes hot reload useful.
# Release builds get no such define and use the copy beside the program.
function(gitease_use_source_resources target)
    target_compile_definitions(${target} PRIVATE
        $<$<CONFIG:Debug>:GITEASE_SOURCE_RESOURCE_DIR="${CMAKE_SOURCE_DIR}/resources">)
endfunction()
