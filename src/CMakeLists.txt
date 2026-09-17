# Dependency direction (no cycles): platform <- core <- ui <- GitEase ; settings <- ui

# ---- platform: the only place allowed to contain OS-specific code ----
add_library(gitease_platform STATIC platform/IPlatform.h)
if(WIN32)
    target_sources(gitease_platform PRIVATE platform/platform_win.cpp)
elseif(APPLE)
    target_sources(gitease_platform PRIVATE platform/platform_mac.cpp)
else()
    target_sources(gitease_platform PRIVATE platform/platform_linux.cpp)
endif()
target_include_directories(gitease_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gitease_platform PUBLIC Qt6::Core PRIVATE Qt6::Gui)
gitease_enable_warnings(gitease_platform)

# ---- core: git service, parsing, models, operation queue (no widget code) ----
add_library(gitease_core STATIC
    core/errors/UserFacingError.h
    core/errors/GitErrorTranslator.h   core/errors/GitErrorTranslator.cpp
    core/fs/PathUtils.h                core/fs/PathUtils.cpp
    core/fs/FileSystemProbe.h          core/fs/FileSystemProbe.cpp
    core/fs/CaseMismatchScanner.h      core/fs/CaseMismatchScanner.cpp
    core/model/FileChange.h
    core/model/FileDiff.h
    core/model/Identity.h
    core/model/BringIn.h
    core/model/PutAsideEntry.h
    core/model/VersionNames.h          core/model/VersionNames.cpp
    core/model/RepoStatus.h
    core/model/FolderInspection.h
    core/model/FileTreeModel.h         core/model/FileTreeModel.cpp
    core/model/Snapshot.h
    core/model/Timeline.h
    core/history/TimelineLayout.h      core/history/TimelineLayout.cpp
    core/parsing/DiffParser.h          core/parsing/DiffParser.cpp
    core/parsing/LogParser.h           core/parsing/LogParser.cpp
    core/parsing/StatusParser.h        core/parsing/StatusParser.cpp
    core/parsing/ProgressParser.h      core/parsing/ProgressParser.cpp
    core/parsing/VersionParser.h       core/parsing/VersionParser.cpp
    core/safety/SafetyPoints.h         core/safety/SafetyPoints.cpp
    core/process/GitCommand.h
    core/process/GitProcess.h          core/process/GitProcess.cpp
    core/process/GitLocator.h          core/process/GitLocator.cpp
    core/service/GitOperation.h        core/service/GitOperation.cpp
    core/service/OperationQueue.h      core/service/OperationQueue.cpp
    core/service/RepositoryState.h     core/service/RepositoryState.cpp
    core/service/IGitBackend.h
    core/service/DiffLoader.h          core/service/DiffLoader.cpp
    core/service/GitService.h          core/service/GitService.cpp
    core/service/GitServicePutAside.cpp
    core/service/GitServiceVersions.cpp
    core/service/ServiceSteps.h        core/service/ServiceSteps.cpp
)
target_link_libraries(gitease_core PUBLIC Qt6::Core gitease_platform)
gitease_enable_warnings(gitease_core)

# ---- settings: QSettings wrappers shared by the app and the UI ----
add_library(gitease_settings STATIC
    app/settings/AppSettings.h       app/settings/AppSettings.cpp
    app/settings/RecentReposStore.h  app/settings/RecentReposStore.cpp
)
target_include_directories(gitease_settings PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gitease_settings PUBLIC Qt6::Core)
gitease_enable_warnings(gitease_settings)

# ---- ui: widgets and dialogs ----
add_library(gitease_ui STATIC
    ui/MainWindow.h                  ui/MainWindow.cpp
    ui/KeptWorkText.h                ui/KeptWorkText.cpp
    ui/OperationFeedback.h           ui/OperationFeedback.cpp
    ui/ThemeController.h             ui/ThemeController.cpp
    ui/pages/WelcomePage.h           ui/pages/WelcomePage.cpp
    ui/pages/RepositoryPage.h        ui/pages/RepositoryPage.cpp
    ui/pages/GitMissingPage.h        ui/pages/GitMissingPage.cpp
    ui/dialogs/BringInDialog.h       ui/dialogs/BringInDialog.cpp
    ui/dialogs/ErrorDialog.h         ui/dialogs/ErrorDialog.cpp
    ui/dialogs/IdentityDialog.h      ui/dialogs/IdentityDialog.cpp
    ui/dialogs/SettingsDialog.h      ui/dialogs/SettingsDialog.cpp
    ui/dialogs/VersionNameDialog.h   ui/dialogs/VersionNameDialog.cpp
    ui/widgets/AppStatusBar.h        ui/widgets/AppStatusBar.cpp
    ui/widgets/BigTabBar.h           ui/widgets/BigTabBar.cpp
    ui/views/ChangesView.h           ui/views/ChangesView.cpp
    ui/views/PutAsideView.h          ui/views/PutAsideView.cpp
    ui/views/TimelineView.h          ui/views/TimelineView.cpp
    ui/widgets/NoticeBar.h           ui/widgets/NoticeBar.cpp
    ui/widgets/DiffView.h            ui/widgets/DiffView.cpp
    ui/widgets/FileTreeDelegate.h    ui/widgets/FileTreeDelegate.cpp
    ui/widgets/TimelineDelegate.h    ui/widgets/TimelineDelegate.cpp
    ui/models/TimelineModel.h        ui/models/TimelineModel.cpp
    ui/widgets/ImageCompareView.h    ui/widgets/ImageCompareView.cpp
    ui/widgets/SnapshotComposer.h    ui/widgets/SnapshotComposer.cpp
    ui/widgets/TextDiffView.h        ui/widgets/TextDiffView.cpp
)
target_link_libraries(gitease_ui PUBLIC Qt6::Widgets gitease_core gitease_settings PRIVATE Qt6::Concurrent)
gitease_enable_warnings(gitease_ui)

# ---- the application ----
configure_file(app/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h" @ONLY)

qt_add_executable(GitEase WIN32 MACOSX_BUNDLE
    app/main.cpp
    app/Application.h app/Application.cpp
)
target_include_directories(GitEase PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(GitEase PRIVATE gitease_ui)
set_target_properties(GitEase PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "GitEase"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.gitease.GitEase"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
gitease_enable_warnings(GitEase)
gitease_deploy_qt_runtime(GitEase)
