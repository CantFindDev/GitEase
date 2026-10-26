# Dependency direction (no cycles): platform <- core <- ui <- GitEase ; settings <- ui

# ---- platform: the only place allowed to contain OS-specific code ----
add_library(gitease_platform STATIC platform/IPlatform.h platform/Keychain.h
                                    platform/BundledRuntime.h platform/BundledRuntime.cpp)
if(WIN32)
    target_sources(gitease_platform PRIVATE platform/platform_win.cpp platform/keychain_win.cpp)
    target_link_libraries(gitease_platform PRIVATE advapi32 ole32 shell32 dwmapi)
elseif(APPLE)
    target_sources(gitease_platform PRIVATE platform/platform_mac.cpp platform/keychain_mac.cpp)
    target_link_libraries(gitease_platform PRIVATE "-framework Security" "-framework CoreFoundation")
else()
    target_sources(gitease_platform PRIVATE platform/platform_linux.cpp platform/keychain_linux.cpp)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
    target_link_libraries(gitease_platform PRIVATE PkgConfig::LIBSECRET)
endif()
target_include_directories(gitease_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gitease_platform PUBLIC Qt6::Core PRIVATE Qt6::Gui)
gitease_enable_warnings(gitease_platform)

# ---- core: git service, parsing, models, operation queue (no widget code) ----
add_library(gitease_core STATIC
    core/i18n/Localization.h            core/i18n/Localization.cpp
    core/log/Log.h                      core/log/Log.cpp
    core/resources/ResourcePaths.h      core/resources/ResourcePaths.cpp
    core/errors/UserFacingError.h    core/errors/UserFacingError.cpp
    core/errors/ErrorCatalog.h         core/errors/ErrorCatalog.cpp
    core/errors/GitErrorTranslator.h   core/errors/GitErrorTranslator.cpp
    core/fs/PathUtils.h                core/fs/PathUtils.cpp
    core/fs/PreviewFiles.h             core/fs/PreviewFiles.cpp
    core/fs/FileSystemProbe.h          core/fs/FileSystemProbe.cpp
    core/fs/CaseMismatchScanner.h      core/fs/CaseMismatchScanner.cpp
    core/model/FileChange.h
    core/model/FileLock.h              core/model/FileLock.cpp
    core/model/People.h                core/model/People.cpp
    core/model/CapybaraLook.h          core/model/CapybaraLook.cpp
    core/model/LargeFileSetup.h
    core/model/FileDiff.h
    core/model/ProjectFiles.h
    core/model/Identity.h
    core/model/BringIn.h
    core/model/LineUp.h                core/model/LineUp.cpp
    core/model/BringBack.h             core/model/BringBack.cpp
    core/model/PutAsideEntry.h
    core/model/VersionNames.h          core/model/VersionNames.cpp
    core/model/RepoStatus.h
    core/model/SyncAdvice.h
    core/model/OnlineClash.h
    core/model/PersonalVersions.h      core/model/PersonalVersions.cpp
    core/model/Servers.h               core/model/Servers.cpp
    core/model/Coordination.h          core/model/Coordination.cpp
    core/model/Presence.h              core/model/Presence.cpp
    core/model/SnapshotTags.h          core/model/SnapshotTags.cpp
    core/model/FolderInspection.h
    core/model/FileBadges.h            core/model/FileBadges.cpp
    core/model/FileTreeModel.h         core/model/FileTreeModel.cpp
    core/preview/AudioPeaks.h          core/preview/AudioPeaks.cpp
    core/preview/MidiFile.h            core/preview/MidiFile.cpp
    core/preview/TimeZoom.h            core/preview/TimeZoom.cpp
    core/preview/FileKinds.h           core/preview/FileKinds.cpp
    core/preview/UnityMaterial.h       core/preview/UnityMaterial.cpp
    core/preview/ShaderGraph.h         core/preview/ShaderGraph.cpp
    core/preview/FmodProject.h         core/preview/FmodProject.cpp
    core/fmod/StudioLink.h             core/fmod/StudioLink.cpp
    core/preview/TextEditing.h         core/preview/TextEditing.cpp
    core/preview/EmbeddedPreview.h     core/preview/EmbeddedPreview.cpp
    core/model/Snapshot.h
    core/model/Selection.h
    core/model/Timeline.h
    core/lfs/BigFiles.h                core/lfs/BigFiles.cpp
    core/lfs/LfsPointer.h              core/lfs/LfsPointer.cpp
    core/lfs/BigFilesAhead.h           core/lfs/BigFilesAhead.cpp
    core/lfs/BigFileStore.h            core/lfs/BigFileStore.cpp
    core/coordination/AutoReserve.h    core/coordination/AutoReserve.cpp
    core/coordination/ReadOnlyGuard.h  core/coordination/ReadOnlyGuard.cpp
    core/coordination/OtherVersionChanges.h core/coordination/OtherVersionChanges.cpp
    core/lfs/LargeFileTypes.h          core/lfs/LargeFileTypes.cpp
    core/lfs/IgnoreList.h              core/lfs/IgnoreList.cpp
    core/lfs/IgnoreTemplates.h         core/lfs/IgnoreTemplates.cpp
    core/history/TimelineLayout.h      core/history/TimelineLayout.cpp
    core/history/Activity.h            core/history/Activity.cpp
    core/history/RailLayout.h         core/history/RailLayout.cpp
    core/history/VersionCards.h        core/history/VersionCards.cpp
    core/merge/MergeDocument.h         core/merge/MergeDocument.cpp
    core/notes/NoteRefs.h              core/notes/NoteRefs.cpp
    core/notes/Notes.h                 core/notes/Notes.cpp
    core/layout/RegionArrangement.h    core/layout/RegionArrangement.cpp
    core/local/Drafts.h                core/local/Drafts.cpp
    core/local/ActionLog.h             core/local/ActionLog.cpp
    core/local/ConsoleHistory.h        core/local/ConsoleHistory.cpp
    core/local/ProjectConfig.h         core/local/ProjectConfig.cpp
    core/launch/ProjectEditors.h       core/launch/ProjectEditors.cpp
    core/local/GiteaseFolder.h         core/local/GiteaseFolder.cpp
    core/local/SharedRecords.h         core/local/SharedRecords.cpp
    core/parsing/DiffParser.h          core/parsing/DiffParser.cpp
    core/parsing/LockParser.h          core/parsing/LockParser.cpp
    core/parsing/LogParser.h           core/parsing/LogParser.cpp
    core/parsing/CommitObject.h        core/parsing/CommitObject.cpp
    core/parsing/StatusParser.h        core/parsing/StatusParser.cpp
    core/parsing/ProgressParser.h      core/parsing/ProgressParser.cpp
    core/parsing/VersionParser.h       core/parsing/VersionParser.cpp
    core/safety/SafetyPoints.h         core/safety/SafetyPoints.cpp
    core/safety/BackupRetention.h      core/safety/BackupRetention.cpp
    core/safety/OpenRepairs.h          core/safety/OpenRepairs.cpp
    core/safety/SecretScan.h           core/safety/SecretScan.cpp
    core/process/GitCommand.h
    core/process/GitCredentials.h      core/process/GitCredentials.cpp
    core/process/CredentialChannel.h   core/process/CredentialChannel.cpp
    core/process/GitIdentity.h         core/process/GitIdentity.cpp
    core/github/HttpClient.h           core/github/HttpClient.cpp
    core/github/GitHub.h               core/github/GitHubApi.cpp
    core/github/DeviceFlow.h           core/github/DeviceFlow.cpp
    core/host/Host.h                   core/host/Host.cpp
    core/host/GitLabApi.h              core/host/GitLabApi.cpp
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
    core/service/GitServiceLineUp.cpp
    core/service/GitServiceActions.cpp
    core/service/GitServiceOnline.cpp
    core/service/GitServiceConflicts.cpp
    core/service/GitServiceConsole.cpp
    core/service/GitServiceLargeFiles.cpp
    core/service/GitServiceIgnore.cpp
    core/service/GitServiceWording.cpp
    core/service/GitServiceRenames.cpp
    core/service/GitServiceServers.cpp
    core/service/GitServicePersonal.cpp
    core/service/GitServiceCoordination.cpp
    core/service/GitServiceNotes.cpp
    core/service/GitServiceShared.cpp
    core/service/GitServiceFiles.cpp
    core/service/GitServiceTutorial.cpp
    core/service/GitServiceFmod.cpp
    core/tutorial/Tour.h               core/tutorial/Tour.cpp
    core/tutorial/PracticeProject.h    core/tutorial/PracticeProject.cpp
    core/tutorial/SampleProjects.h     core/tutorial/SampleProjects.cpp
    core/console/CommandSafety.h       core/console/CommandSafety.cpp
    core/actions/Action.h              core/actions/Action.cpp
    core/manual/Manual.h               core/manual/Manual.cpp
    core/console/AnsiText.h            core/console/AnsiText.cpp
    core/service/ServiceSteps.h        core/service/ServiceSteps.cpp
)
target_link_libraries(gitease_core PUBLIC Qt6::Core Qt6::Network Qt6::Concurrent gitease_platform)
gitease_enable_warnings(gitease_core)
gitease_use_source_resources(gitease_core)

# ---- settings: QSettings wrappers shared by the app and the UI ----
add_library(gitease_settings STATIC
    app/settings/AppSettings.h       app/settings/AppSettings.cpp
    app/settings/RecentReposStore.h  app/settings/RecentReposStore.cpp
    app/settings/ProfileStore.h      app/settings/ProfileStore.cpp
)
target_include_directories(gitease_settings PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gitease_settings PUBLIC Qt6::Core)
gitease_enable_warnings(gitease_settings)

# ---- psd: Qt's picture loading taught to read Photoshop documents (a static image plugin) ----
# Qt imports it by itself into anything that links it, so no Q_IMPORT_PLUGIN is written anywhere.
qt_add_plugin(gitease_psd STATIC CLASS_NAME PsdImagePlugin PLUGIN_TYPE imageformats)
target_sources(gitease_psd PRIVATE ui/imageformats/PsdReader.h ui/imageformats/PsdReader.cpp
                                   ui/imageformats/PsdPlugin.cpp)
target_include_directories(gitease_psd PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(gitease_psd PUBLIC Qt6::Gui)
gitease_enable_warnings(gitease_psd)

# ---- tsf: TinySoundFont (MIT, third_party/TinySoundFont), which plays MIDI files as piano ----
add_library(gitease_tsf STATIC ui/media/TinySoundFont.cpp)
target_include_directories(gitease_tsf SYSTEM PUBLIC "${CMAKE_SOURCE_DIR}/third_party/TinySoundFont")

# ---- gif: gif-h (public domain, third_party/gif-h), which writes animated GIF profile pictures ----
add_library(gitease_gif STATIC ui/media/GifEncoder.h ui/media/GifEncoder.cpp)
target_include_directories(gitease_gif SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/third_party/gif-h")
target_include_directories(gitease_gif PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(gitease_gif PUBLIC Qt6::Gui)

# ---- ui: widgets and dialogs ----
add_library(gitease_ui STATIC
    ui/MainWindow.h                  ui/MainWindow.cpp
    ui/WindowManager.h               ui/WindowManager.cpp
    ui/KeptWorkText.h                ui/KeptWorkText.cpp
    ui/OperationFeedback.h           ui/OperationFeedback.cpp
    ui/tutorial/TourAnchor.h         ui/tutorial/TourAnchor.cpp
    ui/tutorial/TourOverlay.h        ui/tutorial/TourOverlay.cpp
    ui/tutorial/TourController.h     ui/tutorial/TourController.cpp
    ui/tutorial/TypeOut.h            ui/tutorial/TypeOut.cpp
    ui/ThemeController.h             ui/ThemeController.cpp
    ui/theme/Theme.h                 ui/theme/Theme.cpp
    ui/theme/StudioStyle.h         ui/theme/StudioStyle.cpp
    ui/theme/Icons.h                 ui/theme/Icons.cpp
    ui/theme/Mascot.h                ui/theme/Mascot.cpp
    ui/theme/Motion.h                ui/theme/Motion.cpp
    ui/dialogs/IconGalleryDialog.h   ui/dialogs/IconGalleryDialog.cpp
    ui/dialogs/ShortcutsDialog.h     ui/dialogs/ShortcutsDialog.cpp
    ui/shell/Shortcuts.h             ui/shell/Shortcuts.cpp
    ui/shell/EditorLauncher.h        ui/shell/EditorLauncher.cpp
    ui/shell/PresenceTracker.h       ui/shell/PresenceTracker.cpp
    ui/shell/Profile.h               ui/shell/Profile.cpp
    ui/shell/WindowFrame.h           ui/shell/WindowFrame.cpp
    ui/views/ReservedFilesView.h     ui/views/ReservedFilesView.cpp
    ui/dialogs/ComponentGalleryDialog.h ui/dialogs/ComponentGalleryDialog.cpp
    ui/online/HostSession.h        ui/online/HostSession.cpp
    ui/online/Connections.h        ui/online/Connections.cpp
    ui/pages/WelcomePage.h           ui/pages/WelcomePage.cpp
    ui/pages/ProfilePickerPage.h     ui/pages/ProfilePickerPage.cpp
    ui/pages/RepositoryPage.h        ui/pages/RepositoryPage.cpp
    ui/pages/RepositoryTabs.h        ui/pages/RepositoryTabs.cpp
    ui/pages/GitMissingPage.h        ui/pages/GitMissingPage.cpp
    ui/dialogs/BigFileOfferDialog.h  ui/dialogs/BigFileOfferDialog.cpp
    ui/dialogs/SecretWarningDialog.h ui/dialogs/SecretWarningDialog.cpp
    ui/dialogs/BringBackDialog.h     ui/dialogs/BringBackDialog.cpp
    ui/dialogs/BringInDialog.h       ui/dialogs/BringInDialog.cpp
    ui/dialogs/LineUpDialog.h        ui/dialogs/LineUpDialog.cpp
    ui/dialogs/RunActionDialog.h     ui/dialogs/RunActionDialog.cpp
    ui/dialogs/ActionEditorDialog.h  ui/dialogs/ActionEditorDialog.cpp
    ui/dialogs/CloneDialog.h         ui/dialogs/CloneDialog.cpp
    ui/dialogs/ConnectServerDialog.h ui/dialogs/ConnectServerDialog.cpp
    ui/dialogs/AddServerDialog.h     ui/dialogs/AddServerDialog.cpp
    ui/dialogs/PublishDialog.h       ui/dialogs/PublishDialog.cpp
    ui/dialogs/ErrorDialog.h         ui/dialogs/ErrorDialog.cpp
    ui/dialogs/GuideDialog.h         ui/dialogs/GuideDialog.cpp
    ui/dialogs/SampleProjectsDialog.h ui/dialogs/SampleProjectsDialog.cpp
    ui/dialogs/IdentityDialog.h      ui/dialogs/IdentityDialog.cpp
    ui/dialogs/ProfileDialog.h       ui/dialogs/ProfileDialog.cpp
    ui/dialogs/PictureCropDialog.h   ui/dialogs/PictureCropDialog.cpp
    ui/dialogs/PictureDialog.h       ui/dialogs/PictureDialog.cpp
    ui/dialogs/CapybaraDialog.h      ui/dialogs/CapybaraDialog.cpp
    ui/components/PictureEditor.h    ui/components/PictureEditor.cpp
    ui/dialogs/LargeFilesDialog.h    ui/dialogs/LargeFilesDialog.cpp
    ui/dialogs/LeaveVisitDialog.h    ui/dialogs/LeaveVisitDialog.cpp
    ui/dialogs/RewindVersion.h       ui/dialogs/RewindVersion.cpp
    ui/dialogs/MergeEditorDialog.h   ui/dialogs/MergeEditorDialog.cpp
    ui/dialogs/SettingsDialog.h      ui/dialogs/SettingsDialog.cpp
    ui/dialogs/SignInDialog.h        ui/dialogs/SignInDialog.cpp
    ui/dialogs/VersionNameDialog.h   ui/dialogs/VersionNameDialog.cpp
    ui/widgets/AccountButton.h       ui/widgets/AccountButton.cpp
    ui/widgets/AppStatusBar.h        ui/widgets/AppStatusBar.cpp
    ui/widgets/BigTabBar.h           ui/widgets/BigTabBar.cpp
    ui/views/ChangesView.h           ui/views/ChangesView.cpp
    ui/views/ErrorLibraryView.h      ui/views/ErrorLibraryView.cpp
    ui/views/ActionsView.h        ui/views/ActionsView.cpp
    ui/views/ManualView.h         ui/views/ManualView.cpp
    ui/views/GitConsoleView.h        ui/views/GitConsoleView.cpp
    ui/views/HelpView.h              ui/views/HelpView.cpp
    ui/views/ActionLogView.h         ui/views/ActionLogView.cpp
    ui/pages/OnboardingPage.h        ui/pages/OnboardingPage.cpp
    ui/widgets/CodeEditor.h          ui/widgets/CodeEditor.cpp
    ui/dialogs/TextEditorDialog.h    ui/dialogs/TextEditorDialog.cpp
    ui/dialogs/FixWordingDialog.h    ui/dialogs/FixWordingDialog.cpp
    ui/dialogs/ProjectSettingsDialog.h ui/dialogs/ProjectSettingsDialog.cpp
    ui/dialogs/TagListsDialog.h      ui/dialogs/TagListsDialog.cpp
    ui/widgets/TagPicker.h           ui/widgets/TagPicker.cpp
    ui/widgets/TagStrip.h            ui/widgets/TagStrip.cpp
    ui/TagLook.h                     ui/TagLook.cpp
    ui/views/NotesView.h             ui/views/NotesView.cpp
    ui/views/ProjectFilesView.h      ui/views/ProjectFilesView.cpp
    ui/theme/ThemeFiles.h            ui/theme/ThemeFiles.cpp
    ui/theme/ThemeDraft.h            ui/theme/ThemeDraft.cpp
    ui/dialogs/ThemeEditorDialog.h   ui/dialogs/ThemeEditorDialog.cpp
    ui/widgets/ColorPicker.h         ui/widgets/ColorPicker.cpp
    ui/views/ActivityView.h          ui/views/ActivityView.cpp
    ui/widgets/ActivityCharts.h      ui/widgets/ActivityCharts.cpp
    ui/views/PutAsideView.h          ui/views/PutAsideView.cpp
    ui/views/TimelineView.h          ui/views/TimelineView.cpp
    ui/widgets/NoteCard.h            ui/widgets/NoteCard.cpp
    ui/widgets/PresenceButton.h      ui/widgets/PresenceButton.cpp
    ui/widgets/NoticeBar.h           ui/widgets/NoticeBar.cpp
    ui/widgets/DiffView.h            ui/widgets/DiffView.cpp
    ui/widgets/BinaryCard.h          ui/widgets/BinaryCard.cpp
    ui/preview/ThumbnailService.h    ui/preview/ThumbnailService.cpp
    ui/preview/ModelThumbnailer.h    ui/preview/ModelThumbnailer.cpp
    ui/preview/SurfaceMap.h          ui/preview/SurfaceMap.cpp
    ui/widgets/FileTreeDelegate.h    ui/widgets/FileTreeDelegate.cpp
    ui/widgets/FileTableHeader.h     ui/widgets/FileTableHeader.cpp
    ui/widgets/NoteCardView.h        ui/widgets/NoteCardView.cpp
    ui/widgets/GraphView.h           ui/widgets/GraphView.cpp
    ui/components/FileMenu.h         ui/components/FileMenu.cpp
    ui/components/KeepSelection.h    ui/components/KeepSelection.cpp
    ui/components/FloatingPanel.h    ui/components/FloatingPanel.cpp
    ui/components/Paint.h            ui/components/Paint.cpp
    ui/components/FlowLayout.h       ui/components/FlowLayout.cpp
    ui/components/SettingsParts.h    ui/components/SettingsParts.cpp
    ui/components/AvatarPictures.h   ui/components/AvatarPictures.cpp
    ui/components/HoverFader.h            ui/components/HoverFader.cpp
    ui/components/Buttons.h          ui/components/Buttons.cpp
    ui/components/PageScale.h        ui/components/PageScale.cpp
    ui/components/MentionCompleter.h ui/components/MentionCompleter.cpp
    ui/components/ZoomControls.h     ui/components/ZoomControls.cpp
    ui/components/Skeleton.h         ui/components/Skeleton.cpp
    ui/components/FileRefCompleter.h ui/components/FileRefCompleter.cpp
    ui/components/NoteLinks.h        ui/components/NoteLinks.cpp
    ui/components/RowDelegateBase.h  ui/components/RowDelegateBase.cpp
    ui/shell/StudioSelection.h       ui/shell/StudioSelection.cpp
    ui/components/Inputs.h           ui/components/Inputs.cpp
    ui/components/PanelSurface.h     ui/components/PanelSurface.cpp
    ui/components/Labels.h           ui/components/Labels.cpp
    ui/components/Feedback.h         ui/components/Feedback.cpp
    ui/components/PopupPanel.h       ui/components/PopupPanel.cpp
    ui/components/RegionSplit.h      ui/components/RegionSplit.cpp
    ui/shell/MarksLegend.h       ui/shell/MarksLegend.cpp
    ui/shell/RailNav.h               ui/shell/RailNav.cpp
    ui/shell/RailFold.h              ui/shell/RailFold.cpp
    ui/shell/RailTimeline.h          ui/shell/RailTimeline.cpp
    ui/shell/VersionPicker.h         ui/shell/VersionPicker.cpp
    ui/widgets/TimelineDelegate.h    ui/widgets/TimelineDelegate.cpp
    ui/models/TimelineModel.h        ui/models/TimelineModel.cpp
    ui/widgets/ImageCompareView.h    ui/widgets/ImageCompareView.cpp
    ui/widgets/ModelCompareView.h    ui/widgets/ModelCompareView.cpp
    ui/widgets/ShaderGraphView.h     ui/widgets/ShaderGraphView.cpp
    ui/widgets/FmodChangesView.h     ui/widgets/FmodChangesView.cpp
    ui/widgets/ModelMeasure.h        ui/widgets/ModelMeasure.cpp
    ui/widgets/ModelLoader.h         ui/widgets/ModelLoader.cpp
    ui/widgets/AudioCompareView.h    ui/widgets/AudioCompareView.cpp
    ui/widgets/MidiRollView.h        ui/widgets/MidiRollView.cpp
    ui/media/PianoPlayer.h           ui/media/PianoPlayer.cpp
    ui/media/ProducerTagPlayer.h     ui/media/ProducerTagPlayer.cpp
    ui/widgets/VideoCompareView.h    ui/widgets/VideoCompareView.cpp
    ui/widgets/SnapshotComposer.h    ui/widgets/SnapshotComposer.cpp
    ui/widgets/TextDiffView.h        ui/widgets/TextDiffView.cpp
    ui/widgets/SyntaxColours.h       ui/widgets/SyntaxColours.cpp
    ui/widgets/FileVersionDelegate.h ui/widgets/FileVersionDelegate.cpp
    ui/widgets/FileTileDelegate.h    ui/widgets/FileTileDelegate.cpp
    ui/components/FileListControls.h ui/components/FileListControls.cpp
    ui/components/ProjectBadge.h     ui/components/ProjectBadge.cpp
)
target_link_libraries(gitease_ui PUBLIC Qt6::Widgets gitease_core gitease_settings gitease_psd gitease_ksyntaxhighlighting
                                 PRIVATE Qt6::Concurrent Qt6::Svg Qt6::Multimedia Qt6::MultimediaWidgets gitease_tsf gitease_gif
                                         Qt6::Quick Qt6::QuickWidgets
                                         # the 3D importer, read directly to measure a model (ModelMeasure)
                                         Qt6::Quick3DAssetImportPrivate Qt6::Quick3DAssetUtilsPrivate
                                         Qt6::Quick3DUtilsPrivate
                                         # the 3D viewer's own loader: skins placed, animations played together (ModelLoader)
                                         Qt6::Quick3DPrivate Qt6::Quick3DRuntimeRenderPrivate Qt6::QuickTimelinePrivate
                                         # off-screen drawing for 3D thumbnails (ModelThumbnailer)
                                         Qt6::GuiPrivate)
gitease_enable_warnings(gitease_ui)
# The 3D viewer's scene. It is compiled in rather than read from resources/, because it is code,
# not wording or colours: every word and colour it shows is handed to it from C++.
qt_add_resources(gitease_ui "gitease_qml" PREFIX "/gitease" BASE ui/qml FILES ui/qml/ModelCompare.qml ui/qml/ModelThumbnail.qml
                  ui/qml/studio.hdr)

# ---- the application ----
configure_file(app/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h" @ONLY)

qt_add_executable(GitEase WIN32 MACOSX_BUNDLE
    app/main.cpp
    app/Application.h app/Application.cpp
    app/AskPass.h app/AskPass.cpp
)
gitease_app_icon(GitEase)
target_include_directories(GitEase PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(GitEase PRIVATE gitease_ui)
set_target_properties(GitEase PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "GitEase"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.gitease.GitEase"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
gitease_enable_warnings(GitEase)
gitease_deploy_qt_runtime(GitEase QMLDIR "${CMAKE_CURRENT_SOURCE_DIR}/ui/qml")
gitease_bundle_runtime(GitEase)
gitease_copy_resources(GitEase)
gitease_sign_bundle(GitEase) # last: nothing may be copied into the app after it is signed
