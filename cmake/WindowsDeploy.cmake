# gitease_deploy_qt_runtime(<target> [QMLDIR <dir>])
# Windows only: copies the Qt DLLs and plugins next to the executable after each build,
# so the app and tests run from CLion without adding Qt to PATH. No-op elsewhere.
# QMLDIR names the folder of QML files the program loads, so the QML modules they import
# (Qt Quick 3D for the model viewer) are copied too; without it no QML module is deployed.
if(WIN32)
    # All executables deploy into the same bin/ folder; run one link+deploy at a time so
    # parallel windeployqt runs don't fight over the same DLLs.
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS gitease_deploy_pool=1)
endif()

function(gitease_deploy_qt_runtime target)
    if(NOT WIN32)
        return()
    endif()
    cmake_parse_arguments(ARG "" "QMLDIR" "" ${ARGN})
    if(ARG_QMLDIR)
        set(qml_arguments --qmldir "${ARG_QMLDIR}")
    else()
        set(qml_arguments --no-quick-import)
    endif()
    set_property(TARGET ${target} PROPERTY JOB_POOL_LINK gitease_deploy_pool)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND Qt6::windeployqt
            --no-translations
            --no-compiler-runtime
            --no-system-d3d-compiler
            --no-opengl-sw
            ${qml_arguments}
            --verbose 0
            "$<TARGET_FILE:${target}>"
        COMMENT "Copying Qt runtime next to $<TARGET_FILE_NAME:${target}>"
        VERBATIM)
endfunction()
