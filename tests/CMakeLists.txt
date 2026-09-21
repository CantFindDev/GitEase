# Shared helpers for tests (temporary repositories etc.)
add_library(gitease_test_support STATIC
    support/OperationTracker.h
    support/TempRepo.h support/TempRepo.cpp
)
target_include_directories(gitease_test_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gitease_test_support PUBLIC Qt6::Core Qt6::Test)
gitease_enable_warnings(gitease_test_support)

# gitease_add_test(<name> SOURCES <files...> [LIBRARIES <targets...>])
# One executable per Qt Test class, registered with CTest.
function(gitease_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBRARIES" ${ARGN})
    qt_add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Test gitease_test_support ${ARG_LIBRARIES})
    gitease_enable_warnings(${name})
    gitease_deploy_qt_runtime(${name}) # tests need Qt6Test too, which the app doesn't deploy
    gitease_copy_resources(${name}) # tests read the shipped wording and host rules
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()

gitease_add_test(tst_localization    SOURCES tst_localization.cpp    LIBRARIES gitease_core)
gitease_add_test(tst_log             SOURCES tst_log.cpp             LIBRARIES gitease_core)
gitease_add_test(tst_theme           SOURCES tst_theme.cpp           LIBRARIES gitease_ui)
gitease_add_test(tst_icons           SOURCES tst_icons.cpp           LIBRARIES gitease_ui)
gitease_add_test(tst_statusparser    SOURCES tst_statusparser.cpp    LIBRARIES gitease_core)
gitease_add_test(tst_parsers         SOURCES tst_parsers.cpp         LIBRARIES gitease_core)
gitease_add_test(tst_pathutils       SOURCES tst_pathutils.cpp       LIBRARIES gitease_core)
gitease_add_test(tst_errortranslator SOURCES tst_errortranslator.cpp LIBRARIES gitease_core)
gitease_add_test(tst_settings        SOURCES tst_settings.cpp        LIBRARIES gitease_settings)
gitease_add_test(tst_gitservice      SOURCES tst_gitservice.cpp      LIBRARIES gitease_core)
gitease_add_test(tst_diffparser      SOURCES tst_diffparser.cpp      LIBRARIES gitease_core)
gitease_add_test(tst_filetreemodel   SOURCES tst_filetreemodel.cpp   LIBRARIES gitease_core)
gitease_add_test(tst_logparser       SOURCES tst_logparser.cpp       LIBRARIES gitease_core)
gitease_add_test(tst_timelinelayout  SOURCES tst_timelinelayout.cpp  LIBRARIES gitease_core)
gitease_add_test(tst_history         SOURCES tst_history.cpp         LIBRARIES gitease_core)
gitease_add_test(tst_snapshots       SOURCES tst_snapshots.cpp       LIBRARIES gitease_core)
gitease_add_test(tst_versions        SOURCES tst_versions.cpp        LIBRARIES gitease_core)
gitease_add_test(tst_online          SOURCES tst_online.cpp          LIBRARIES gitease_core)
gitease_add_test(tst_merge           SOURCES tst_merge.cpp           LIBRARIES gitease_core)
gitease_add_test(tst_console         SOURCES tst_console.cpp         LIBRARIES gitease_core)
gitease_add_test(tst_largefiles      SOURCES tst_largefiles.cpp      LIBRARIES gitease_core)
gitease_add_test(tst_bundled         SOURCES tst_bundled.cpp         LIBRARIES gitease_core)
