#include "ui/components/PanelSurface.h"
#include "ui/pages/RepositoryPage.h"
#include "core/fmod/StudioLink.h"
#include "core/local/SharedRecords.h"
#include "core/process/GitCredentials.h"
#include "core/i18n/Localization.h"
#include "app/settings/AppSettings.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/lfs/BigFiles.h"
#include "core/lfs/IgnoreTemplates.h"
#include "core/model/SyncAdvice.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BigFileOfferDialog.h"
#include "ui/dialogs/BringInDialog.h"
#include "ui/dialogs/LineUpDialog.h"
#include "ui/dialogs/RewindVersion.h"
#include "ui/dialogs/ConnectServerDialog.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/LargeFilesDialog.h"
#include "ui/dialogs/ProjectSettingsDialog.h"
#include "ui/dialogs/TagListsDialog.h"
#include "ui/media/ProducerTagPlayer.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/components/AvatarPictures.h"
#include "ui/components/RegionSplit.h"
#include "core/notes/Notes.h"
#include "core/model/Identity.h"
#include "core/local/ProjectConfig.h"
#include "ui/dialogs/PublishDialog.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "core/model/VersionNames.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/views/ChangesView.h"
#include "ui/views/NotesView.h"
#include "ui/shell/StudioSelection.h"
#include "ui/views/ActivityView.h"
#include "ui/views/ProjectFilesView.h"
#include "ui/views/PutAsideView.h"
#include "ui/views/ActionsView.h"
#include "ui/views/GitConsoleView.h"
#include "ui/views/HelpView.h"
#include "ui/views/ReservedFilesView.h"
#include "ui/dialogs/ShortcutsDialog.h"
#include "ui/shell/Shortcuts.h"
#include "ui/views/TimelineView.h"
#include "core/errors/ErrorCatalog.h"
#include "core/lfs/BigFilesAhead.h"
#include "ui/components/Buttons.h"
#include "ui/components/Feedback.h"
#include "ui/components/Inputs.h"
#include "ui/components/NoteLinks.h"
#include "ui/widgets/SnapshotComposer.h"
#include "ui/widgets/NoteCard.h"
#include "ui/shell/MarksLegend.h"
#include "ui/shell/RailFold.h"
#include "ui/shell/RailNav.h"
#include "ui/widgets/PresenceButton.h"
#include "ui/dialogs/ProfileDialog.h"
#include "ui/shell/RailTimeline.h"
#include "ui/shell/VersionPicker.h"
#include "ui/tutorial/TourAnchor.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/NoticeBar.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QApplication>
#include <QComboBox>
#include <QChildEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QLocale>
#include <QNetworkInformation>
#include <QScreen>
#include <QTabBar>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QShowEvent>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The least height Changed files needs for its composer, toolbar and a few file rows without overlap.
constexpr int kChangesMinHeight = 460;
/// How many versions the "own copy" notice names before it says "and N more".
constexpr int kNamedAdoptedVersions = 3;

QIcon colorDot(const QColor &color, bool hollow = false)
{
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 5));
    painter.setBrush(hollow ? QBrush(Qt::transparent) : QBrush(color));
    painter.drawEllipse(QRectF(5, 5, 22, 22));
    return QIcon(pixmap);
}

/// True when the computer says the connection is metered (a phone's hotspot, a capped plan). False
/// when it can't tell: the backend that knows is loaded once, the first time this is asked.
bool connectionIsMetered()
{
    static const bool loaded = QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Metered);
    const QNetworkInformation *information = QNetworkInformation::instance();
    return loaded && information && information->isMetered();
}

} // namespace

RepositoryPage::RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, HostSession &session,
                               app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_session(session)
    , m_sync(new PillButton(QString(), PillButton::Variant::Primary, this))
    , m_checkTimer(new QTimer(this))
    , m_versionPicker(new VersionPicker(this))
    , m_bringInMenu(new QMenu(this))
    , m_moreMenu(new QMenu(this))
    , m_versionHint(new QLabel(this))
    , m_visitNotice(new NoticeBar(NoticeBar::Tone::Info, this))
    , m_ignoreNotice(new NoticeBar(NoticeBar::Tone::Info, this))
    , m_decisionNotice(new NoticeBar(NoticeBar::Tone::Warning, this))
    , m_undoNotice(new NoticeBar(NoticeBar::Tone::Neutral, this))
    , m_tabBar(new RailNav(this))
    , m_timeline(new RailTimeline(backend, this))
    , m_viewToggle(new SegmentedToggle(this))
    , m_screens(new QStackedWidget(this))
    , m_changes(new ChangesView(backend, platform, settings,
                                [this](const QString &message, std::function<void()> undo) { showUndo(message, std::move(undo)); },
                                m_screens))
    , m_history(new TimelineView(backend, platform, TimelineView::Mode::CurrentVersion, settings, m_screens))
    , m_allVersions(new TimelineView(backend, platform, TimelineView::Mode::AllVersions, settings, m_screens))
    , m_putAside(new PutAsideView(backend, platform, settings, m_screens))
    , m_help(new HelpView(m_state, m_screens))
    , m_files(new ProjectFilesView(backend, platform, settings, m_screens))
    , m_notes(new NotesView(backend, m_screens))
    , m_selection(new StudioSelection(this))
    , m_reserved(new ReservedFilesView(backend, platform, m_screens))
    , m_console(new GitConsoleView(backend, settings, m_screens))
    , m_actionsView(new ActionsView(backend, m_screens))
{
    // The project's name lives on its tab and its folder in the tab's tooltip; the rail footer opens
    // the folder. Nothing that used to be in the header is gone, only moved (docs/ui/03 §3).
    auto *showFolder = new IconButton(QStringLiteral("open-folder"), core::L(QStringLiteral("project.showProjectsFilesFileManager")),
                                      this, false);
    connect(showFolder, &QToolButton::clicked, this, [this, &platform] { platform.revealInFileManager(m_state.root()); });

    // ---- The rail: which version you're on, what you can do with versions, and Sync ----
    // One control for "which version, and what to do with versions" (docs/ui/04 §3): the list, a
    // search, and New version / Bring in / Rename, remove in its footer.
    m_versionPicker->setMenus(m_bringInMenu, m_moreMenu);
    connect(m_versionPicker, &VersionPicker::versionPicked, this, &RepositoryPage::onVersionPicked);
    connect(m_versionPicker, &VersionPicker::newVersionRequested, this, &RepositoryPage::startNewVersion);
    connect(m_versionPicker, &VersionPicker::lineUpRequested, this, [this] { lineUp(); });
    connect(m_versionPicker, &VersionPicker::versionMenuRequested, this, &RepositoryPage::showVersionMenu);
    connect(m_bringInMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildBringInMenu);
    m_moreMenu->setToolTipsVisible(true);
    connect(m_moreMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildMoreMenu);

    m_versionHint->setWordWrap(true);
    m_versionHint->setFont(themeFont(QStringLiteral("sm")));
    m_versionHint->setForegroundRole(QPalette::PlaceholderText);

    m_sync->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_sync, &QPushButton::clicked, this, &RepositoryPage::onSyncClicked);
    auto *checkNow = new IconButton(QStringLiteral("refresh"), Shortcuts::tip(core::L(QStringLiteral("rail.checkNow")), QStringLiteral("checkOnline")), this, false);
    connect(checkNow, &QToolButton::clicked, this, &RepositoryPage::checkOnline);

    m_syncStop = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("sync.stop")), this, false);
    m_syncProgress = new ProgressLine(this);
    m_syncHint = new QLabel(this);
    m_syncNotice = new NoticeBar(NoticeBar::Tone::Warning, this);
    auto *syncRow = new QHBoxLayout;
    syncRow->setSpacing(themeSpace(QStringLiteral("xs")));
    syncRow->addWidget(m_sync, 1);
    syncRow->addWidget(m_syncStop);
    syncRow->addWidget(checkNow);
    m_syncStop->hide();
    m_syncProgress->hide();
    connect(m_syncStop, &QToolButton::clicked, this, [this] {
        if (m_syncing)
            m_syncing->cancel();
    });
    m_syncHint->setWordWrap(true);
    m_syncHint->setFont(themeFont(QStringLiteral("sm")));
    m_syncHint->setForegroundRole(QPalette::PlaceholderText);
    m_syncHint->hide();
    m_syncNotice->setIconName(QStringLiteral("warning"));
    m_syncNotice->hide();

    // ---- Notices ----
    // Each bar says what it is with a picture as well as with its colour (docs/07).
    m_visitNotice->setIconName(QStringLiteral("history"));
    m_decisionNotice->setIconName(QStringLiteral("conflict"));
    m_undoNotice->setIconName(QStringLiteral("undo"));
    m_visitNotice->setText(core::L(QStringLiteral("project.wentBackOldSnapshotFilesLook")));
    QPushButton *returnLatest = m_visitNotice->addButton(core::L(QStringLiteral("project.returnLatest")));
    markTourAnchor(returnLatest, QStringLiteral("notice.visitReturn"));
    connect(returnLatest, &QPushButton::clicked, this, [this] { whenSucceeded(this, m_backend.returnToLatest(), [] {}); });
    connect(m_visitNotice->addButton(core::L(QStringLiteral("project.keepWorkingHereMore"))), &QPushButton::clicked, this, &RepositoryPage::startNewVersion);
    QPushButton *rewindHere = m_visitNotice->addButton(core::L(QStringLiteral("project.rewindHereMore")));
    rewindHere->setToolTip(core::L(QStringLiteral("history.rewindHint")));
    connect(rewindHere, &QPushButton::clicked, this, [this] {
        const core::RepoStatus &status = m_state.status();
        core::Snapshot visited;
        visited.id = status.headCommit;
        confirmAndRewind(this, m_backend, visited, status.visitReturnVersion,
                         [this](const QString &message, std::function<void()> undo) { showUndo(message, std::move(undo)); });
    });
    m_visitNotice->hide();
    m_lockNotice = new NoticeBar(NoticeBar::Tone::Warning, this);
    m_lockNotice->setIconName(QStringLiteral("lock"));
    m_lockNotice->hide();
    connect(&m_state, &core::RepositoryState::historyLockChanged, this, [this] {
        const std::optional<core::HistoryLock> &held = m_state.historyLock();
        m_lockNotice->setVisible(held.has_value());
        if (held) {
            m_lockNotice->setText(core::L(QStringLiteral("project.historyLocked"), {{QStringLiteral("person"), held->ownerName}}));
            m_lockNotice->setToolTip(held->reason);
        }
        m_checkTimer->setInterval(held ? core::Coordination::kLockedPollSeconds * 1000 : 5 * 60 * 1000);
        updateSyncButton();
    });
    m_adoptNotice = new NoticeBar(NoticeBar::Tone::Info, this);
    m_adoptNotice->setIconName(QStringLiteral("versions"));
    m_adoptNotice->setToolTip(core::L(QStringLiteral("project.adoptedCopiesHint")));
    connect(m_adoptNotice->addButton(core::L(QStringLiteral("project.ok"))), &QPushButton::clicked, m_adoptNotice, &QWidget::hide);
    m_adoptNotice->hide();
    m_renameNotice = new NoticeBar(NoticeBar::Tone::Info, this);
    m_renameNotice->setIconName(QStringLiteral("versions"));
    connect(m_renameNotice->addButton(core::L(QStringLiteral("project.ok"))), &QPushButton::clicked, m_renameNotice, &QWidget::hide);
    m_renameNotice->hide();
    m_copyNotice = new NoticeBar(NoticeBar::Tone::Info, this);
    m_copyNotice->setIconName(QStringLiteral("server"));
    connect(m_copyNotice->addButton(core::L(QStringLiteral("project.ok"))), &QPushButton::clicked, m_copyNotice, &QWidget::hide);
    m_copyNotice->hide();
    m_templateNotice = new NoticeBar(NoticeBar::Tone::Info, this);
    m_templateNotice->setIconName(QStringLiteral("filter"));
    connect(m_templateNotice->addButton(core::L(QStringLiteral("ignoreSuggest.yes"))), &QPushButton::clicked, this, [this] {
        m_templateNotice->hide();
        whenSucceeded(this, m_backend.applyIgnoreTemplate(m_suggestedTemplate), [] {});
    });
    connect(m_templateNotice->addButton(core::L(QStringLiteral("ignoreSuggest.no"))), &QPushButton::clicked, this, [this] {
        core::IgnoreTemplates::decline(m_state.localFolder(), m_suggestedTemplate);
        m_templateNotice->hide();
    });
    m_templateNotice->hide();
    // The project is online on a host this profile isn't signed in to: say so, rather than asking
    // for a password in the background (the online features wait until then). Which account signs
    // in follows the project's address, whatever the profile's name and email come from.
    m_signInNotice = new NoticeBar(NoticeBar::Tone::Info, this);
    m_signInNotice->setIconName(QStringLiteral("github"));
    m_signInButton = m_signInNotice->addButton(core::L(QStringLiteral("project.signInButton")));
    connect(m_signInButton, &QPushButton::clicked, this, &RepositoryPage::signInToProjectHost);
    // A server the person doesn't want to connect: the bar isn't offered for it again on this computer.
    m_declineServerButton = m_signInNotice->addButton(core::L(QStringLiteral("project.declineServerButton")));
    m_declineServerButton->setToolTip(core::L(QStringLiteral("project.declineServerHint")));
    connect(m_declineServerButton, &QPushButton::clicked, this, [this] {
        core::declineServer(m_state.localFolder(), unconnectedServer().id());
        updateSignInNotice();
    });
    m_signInNotice->hide();
    connect(&Profile::instance().connections(), &Connections::changed, this, [this] {
        updateSignInNotice();
        updateSyncButton();
        if (!needsSignIn())
            checkOnline();
    });
    m_clashNotice = new NoticeBar(NoticeBar::Tone::Warning, this);
    m_clashNotice->setIconName(QStringLiteral("warning"));
    connect(m_clashNotice->addButton(core::L(QStringLiteral("clash.syncNow"))), &QPushButton::clicked, this, [this] {
        m_clashNotice->hide();
        startSync();
    });
    connect(m_clashNotice->addButton(core::L(QStringLiteral("clash.notNow"))), &QPushButton::clicked, this, [this] {
        m_dismissedClashes.clear();
        for (const core::OnlineClash &clash : m_state.onlineClashes())
            m_dismissedClashes.append(clash.path);
        m_clashNotice->hide();
    });
    m_clashNotice->hide();
    connect(&m_state, &core::RepositoryState::onlineClashesChanged, this, &RepositoryPage::updateClashNotice);
    m_producerTags = new ProducerTagPlayer(this);
    m_presenceTimer = new QTimer(this);
    m_presenceTimer->setInterval(core::Presence::kHeartbeatMinutes * 60 * 1000);
    connect(m_presenceTimer, &QTimer::timeout, this, &RepositoryPage::sharePresence);
    m_presenceTimer->start();
    connect(&PresenceTracker::instance(), &PresenceTracker::statusChanged, this, &RepositoryPage::sharePresence);
    connect(&Profile::instance(), &Profile::changed, this, &RepositoryPage::sharePresence);
    connect(&m_state, &core::RepositoryState::presenceChanged, this, [this] { AvatarPictures::instance().takeFrom(m_state.presence()); });
    connect(m_timeline, &RailTimeline::mentionedYou, this, [this](const core::Note &note) {
        if (m_settings.notifyMentions() && !PresenceTracker::instance().isMuted(note.userId))
            PresenceTracker::instance().notify(core::L(QStringLiteral("presence.mentionTitle"), {{QStringLiteral("name"), note.author}}),
                                               note.text.left(200));
    });
    connect(m_timeline, &RailTimeline::teammateWorkArrived, this, [this](const QStringList &emails) {
        const bool anyoneUnmuted = std::any_of(emails.cbegin(), emails.cend(), [](const QString &email) {
            return !PresenceTracker::instance().isMuted(core::noteUserId(email));
        });
        if (m_settings.notifyArrivals() && anyoneUnmuted) {
            PresenceTracker::instance().notify(core::L(QStringLiteral("presence.arrivedTitle")),
                                               core::L(QStringLiteral("presence.arrivedBody"),
                                                       {{QStringLiteral("project"), QFileInfo(m_state.root()).fileName()}}));
        }
        if (!m_settings.producerTagsEnabled() || !PresenceTracker::instance().mayNotify())
            return;
        for (const QString &email : emails) {
            if (email.compare(m_myEmail, Qt::CaseInsensitive) == 0 || PresenceTracker::instance().isMuted(core::noteUserId(email)))
                continue;
            const QString file = ProducerTagPlayer::tagFile(m_state.presence(), m_state.root(), core::noteUserId(email));
            if (!file.isEmpty()) {
                m_producerTags->play(file, m_settings.producerTagVolume());
                return;
            }
        }
    });
    m_ignoreNotice->setIconName(QStringLiteral("filter"));
    m_ignoreNotice->setText(core::L(QStringLiteral("project.ignoreListChanged")));
    m_ignoreNotice->setToolTip(core::L(QStringLiteral("project.ignoreListChangedHint")));
    connect(m_ignoreNotice->addButton(core::L(QStringLiteral("project.ignoreListSave"))), &QPushButton::clicked, this, [this] {
        const QList<core::FileChange> changes = m_state.status().ignoreListChanges();
        if (!changes.isEmpty())
            whenSucceeded(this, m_backend.saveSnapshot(core::L(QStringLiteral("project.ignoreListSnapshot")), changes), [] {});
    });
    connect(m_ignoreNotice->addButton(core::L(QStringLiteral("project.ignoreListUndo"))), &QPushButton::clicked, this, [this] {
        const QList<core::FileChange> changes = m_state.status().ignoreListChanges();
        if (!changes.isEmpty())
            whenSucceeded(this, m_backend.discardChanges(changes), [] {});
    });
    m_ignoreNotice->hide();
    m_decisionNotice->hide();
    m_undoNotice->hide();

    // ---- Tabs ----
    m_tabBar->addTab(core::L(QStringLiteral("project.changedFiles")), core::L(QStringLiteral("project.editFilesSaveSnapshot")), QStringLiteral("changed-files"));
    m_tabBar->addTab(core::L(QStringLiteral("project.history")), core::L(QStringLiteral("project.everySnapshotVersionYoure")), QStringLiteral("history"));
    m_tabBar->addTab(core::L(QStringLiteral("project.allVersions")), core::L(QStringLiteral("project.everyVersionSideBySide")), QStringLiteral("versions"));
    m_tabBar->addTab(core::L(QStringLiteral("project.putAside")), core::L(QStringLiteral("project.workKeptSafeLater")), QStringLiteral("put-aside"));
    m_tabBar->addTab(core::L(QStringLiteral("project.help")), core::L(QStringLiteral("project.guideErrorCodesGitCommands")), QStringLiteral("help"));
    m_tabBar->addTab(core::L(QStringLiteral("project.fileTree")), core::L(QStringLiteral("project.fileTreeHint")), QStringLiteral("folder"));
    m_tabBar->addTab(core::L(QStringLiteral("project.notes")), core::L(QStringLiteral("project.notesHint")), QStringLiteral("edit-file"));
    m_tabBar->addTab(core::L(QStringLiteral("project.reserved")), core::L(QStringLiteral("project.reservedHint")), QStringLiteral("lock"));
    m_tabBar->addTab(core::L(QStringLiteral("project.console")), core::L(QStringLiteral("project.consoleHint")), QStringLiteral("console"));
    m_tabBar->addTab(core::L(QStringLiteral("project.actions")), core::L(QStringLiteral("project.actionsHint")), QStringLiteral("action"));
    m_tabBar->addTab(core::L(QStringLiteral("project.activity")), core::L(QStringLiteral("project.activityHint")), QStringLiteral("activity"));
    m_activity = new ActivityView(backend, m_screens);
    m_tabBar->setShortcutId(ReservedTab, QStringLiteral("sectionReserved"));
    m_tabBar->setShortcutId(HelpTab, QStringLiteral("sectionHelp"));
    m_tabBar->setShortcutId(ConsoleTab, QStringLiteral("sectionConsole"));
    m_tabBar->setShortcutId(NotesTab, QStringLiteral("sectionNotes"));
    // One screen at a time, in the order of the Tab enum; the rail chooses which (docs/07).
    for (QWidget *screen : {static_cast<QWidget *>(m_changes), static_cast<QWidget *>(m_history),
                            static_cast<QWidget *>(m_allVersions), static_cast<QWidget *>(m_putAside),
                            static_cast<QWidget *>(m_help), static_cast<QWidget *>(m_files), static_cast<QWidget *>(m_notes),
                            static_cast<QWidget *>(m_reserved), static_cast<QWidget *>(m_console),
                            static_cast<QWidget *>(m_actionsView), static_cast<QWidget *>(m_activity)}) {
        screen->setMinimumSize(320, screen == m_changes ? kChangesMinHeight : 200);
        m_screens->addWidget(screen);
    }
    connect(m_tabBar, &RailNav::currentChanged, this, &RepositoryPage::showTab);
    // The rail's list and switch are the other ways to reach the first three sections.
    m_tabBar->setCardVisible(ChangesTab, false);
    m_tabBar->setCardVisible(HistoryTab, false);
    m_tabBar->setCardVisible(AllVersionsTab, false);
    m_tabBar->setCardVisible(FilesTab, false);
    m_tabBar->setCardVisible(ActivityTab, false);
    m_tabBar->setCompact(true);
    m_history->setListVisible(false); // the rail is the list; the History panel shows the chosen snapshot
    const UndoPresenter undo = [this](const QString &message, std::function<void()> action) { showUndo(message, std::move(action)); };
    m_history->setUndoPresenter(undo);
    m_allVersions->setUndoPresenter(undo);
    m_putAside->setUndoPresenter(undo);
    m_viewToggle->addOption(QStringLiteral("history"), core::L(QStringLiteral("rail.sections.timeline")));
    m_viewToggle->addOption(QStringLiteral("activity"), core::L(QStringLiteral("rail.sections.activity")));
    m_viewToggle->addOption(QStringLiteral("versions"), core::L(QStringLiteral("rail.sections.allVersions")));
    m_viewToggle->addOption(QStringLiteral("folder"), core::L(QStringLiteral("rail.sections.fileTree")));
    m_viewToggle->setWraps(true); // four sections: two lines in a narrow rail rather than icons alone
    m_viewToggle->setAccessibleName(core::L(QStringLiteral("rail.sections.switcherName")));
    m_viewToggle->setToolTip(Shortcuts::tip(core::L(QStringLiteral("rail.sections.timeline")), QStringLiteral("sectionChanges")) + QLatin1Char('\n')
                             + Shortcuts::tip(core::L(QStringLiteral("rail.sections.activity")), QStringLiteral("sectionActivity")) + QLatin1Char('\n')
                             + Shortcuts::tip(core::L(QStringLiteral("rail.sections.allVersions")), QStringLiteral("sectionAllVersions")) + QLatin1Char('\n')
                             + Shortcuts::tip(core::L(QStringLiteral("rail.sections.fileTree")), QStringLiteral("sectionFileTree")));
    connect(m_viewToggle, &SegmentedToggle::currentIndexChanged, this, [this](int index) {
        if (index == 1) {
            m_tabBar->setCurrentIndex(ActivityTab);
        } else if (index == 2) {
            m_tabBar->setCurrentIndex(AllVersionsTab);
        } else if (index == 3) {
            m_tabBar->setCurrentIndex(FilesTab);
        } else if (m_tabBar->currentIndex() != ChangesTab && m_tabBar->currentIndex() != HistoryTab) {
            m_tabBar->setCurrentIndex(ChangesTab);
            m_timeline->selectChangedFiles();
        }
    });
    auto *railSearch = new SearchField(core::L(QStringLiteral("rail.search.placeholder")), this);
    markTourAnchor(railSearch, QStringLiteral("rail.search"));
    m_railSearch = railSearch;
    connect(railSearch, &SearchField::searchChanged, m_timeline, &RailTimeline::setFilter);
    connect(m_timeline, &RailTimeline::matchCountChanged, railSearch, [railSearch](int count) {
        railSearch->setMatchCount(railSearch->text().isEmpty() ? -1 : count);
    });
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, railSearch, [railSearch] {
        railSearch->setFocus(Qt::ShortcutFocusReason);
        railSearch->selectAll();
    });
    connect(m_timeline, &RailTimeline::changedFilesMenuRequested, this, [this](const QPoint &where) {
        QMenu menu(this);
        m_changes->addCardActions(menu);
        menu.exec(where);
    });
    connect(m_timeline, &RailTimeline::incomingMenuRequested, this, [this](const QPoint &where) {
        QMenu menu(this);
        QAction *sync = menu.addAction(themeIcon(QStringLiteral("sync")), m_sync->text());
        sync->setEnabled(m_sync->isEnabled());
        connect(sync, &QAction::triggered, this, &RepositoryPage::onSyncClicked);
        menu.exec(where);
    });
    connect(m_timeline, &RailTimeline::rowMenuRequested, this, [this](const QPoint &where) {
        // The rail chose the row a moment ago; the History panel now has it and owns its actions.
        m_history->showMenuForSelection(where);
    });
    auto *legend = new IconButton(QStringLiteral("info"), core::L(QStringLiteral("rail.legend.title")), this, false);
    connect(legend, &QToolButton::clicked, this, [legend] { MarksLegend::popup(legend); });
    connect(m_changes, &ChangesView::syncRequested, this, &RepositoryPage::onSyncClicked);
    connect(m_changes, &ChangesView::bringInRequested, this, [this](const QString &source, const QString &shownName) { bringIn(source, shownName); });
    connect(m_timeline, &RailTimeline::changedFilesChosen, this, [this] { m_tabBar->setCurrentIndex(ChangesTab); });
    connect(m_timeline, &RailTimeline::snapshotChosen, this, [this](const core::Snapshot &snapshot) {
        m_history->showSnapshotById(snapshot.id);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    connect(m_timeline, &RailTimeline::incomingChosen, this, [this](const core::Snapshot &snapshot) {
        m_history->showIncoming(snapshot);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    connect(m_history, &TimelineView::syncRequested, this, &RepositoryPage::onSyncClicked);
    connect(m_allVersions, &TimelineView::lineUpRequested, this, &RepositoryPage::lineUp);
    connect(m_history, &TimelineView::fileNotInSnapshot, this, [this](const QString &path) {
        m_tabBar->setCurrentIndex(FilesTab);
        m_files->reveal(path);
    });
    connect(&NoteLinks::instance(), &NoteLinks::activated, this, [this](QWidget *from, const QString &path, const QString &snapshotId) {
        if (from && isAncestorOf(from))
            followFileRef(path, snapshotId);
    });
    const auto changedFirst = [this] {
        QStringList paths;
        for (const core::FileChange &file : m_state.status().shownFiles())
            paths.append(file.path);
        return paths;
    };
    const auto everyFile = [this] { return m_projectFiles; };
    m_changes->composer()->setFileSource(changedFirst, everyFile);
    m_history->setFileSource(changedFirst, everyFile);
    m_notes->setFileSource(changedFirst, everyFile);
    for (DiffView *viewer : m_screens->findChildren<DiffView *>())
        viewer->setFileSource(changedFirst, everyFile);
    for (DiffView *viewer : m_screens->findChildren<DiffView *>()) {
        viewer->setNoteTarget([this] {
            const core::Snapshot shown = m_tabBar->currentIndex() == HistoryTab ? m_history->shownSnapshot() : core::Snapshot();
            return shown.id.isEmpty() ? m_timeline->latestSnapshot() : shown;
        });
    }
    // A snapshot's notes on their own: from its note mark in the rail or "View N notes" on its page.
    const auto openSnapshotNotes = [this](const QString &snapshotId) {
        m_notes->setGroups(m_timeline->noteGroups(), [this](const QString &userId) { return m_timeline->emailForUserId(userId); });
        m_notes->setPeople(m_timeline->people());
        m_notesScoped = true;
        m_tabBar->setCurrentIndex(NotesTab);
        m_notesScoped = false;
        m_notes->showSnapshotNotes(snapshotId);
    };
    connect(m_timeline, &RailTimeline::notesRequested, this, openSnapshotNotes);
    connect(m_history, &TimelineView::notesRequested, this, openSnapshotNotes);
    connect(m_timeline, &RailTimeline::noteChosen, this, [this](const QString &snapshotId, int noteIndex) {
        m_notes->setGroups(m_timeline->noteGroups(), [this](const QString &userId) { return m_timeline->emailForUserId(userId); });
        m_notes->setPeople(m_timeline->people());
        m_notes->showNote(snapshotId, noteIndex);
        m_tabBar->setCurrentIndex(NotesTab);
    });
    m_changes->setSelection(m_selection);
    m_history->setSelection(m_selection);
    m_history->setEmailLookup([this](const QString &userId) { return m_timeline->emailForUserId(userId); });
    connect(m_timeline, &RailTimeline::changedFilesChosen, this, [this] {
        m_selection->setItem({core::RailItem::Kind::ChangedFiles, QString()});
    });
    connect(m_timeline, &RailTimeline::snapshotChosen, this, [this](const core::Snapshot &snapshot) {
        m_selection->setItem({core::RailItem::Kind::Snapshot, snapshot.id});
    });
    connect(m_timeline, &RailTimeline::notesChanged, this, [this] {
        m_notes->setGroups(m_timeline->noteGroups(), [this](const QString &userId) { return m_timeline->emailForUserId(userId); });
        m_notes->setPeople(m_timeline->people());
        m_changes->setPeople(m_timeline->people());
        m_history->setPeople(m_timeline->people());
    });
    connect(m_notes, &NotesView::snapshotRequested, this, [this](const core::Snapshot &snapshot) {
        m_timeline->selectSnapshot(snapshot.id);
        m_history->showSnapshotById(snapshot.id);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    // A snapshot picked in Activity may be on any version: All versions has every one of them.
    connect(m_activity, &ActivityView::snapshotRequested, this, [this](const core::Snapshot &snapshot) {
        m_allVersions->showSnapshotById(snapshot.id);
        m_tabBar->setCurrentIndex(AllVersionsTab);
    });
    connect(m_timeline, &RailTimeline::keptChosen, this, [this](const core::PutAsideEntry &entry) {
        m_history->showKeptByRef(entry.ref);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    addShortcuts();

    // The rail on the left, the workspace on the right, separated by space rather than a line.
    const int gutter = themeSpace(QStringLiteral("lg"));
    auto *rail = new PanelSurface(QStringLiteral("color.bg.panel"), Qt::RightEdge, this);
    m_rail = rail;
    rail->setAccessibleName(core::L(QStringLiteral("rail.name")));
    auto *railLayout = new QVBoxLayout(rail);
    railLayout->setContentsMargins(gutter, gutter, themeSpace(QStringLiteral("sm")), gutter);
    railLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    m_serverSwitch = new PillButton(QString(), PillButton::Variant::Ghost, rail);
    m_serverSwitch->setIconName(QStringLiteral("server"));
    m_serverSwitch->setToolTip(core::L(QStringLiteral("servers.switchHint")));
    m_serverMenu = new QMenu(m_serverSwitch);
    m_serverMenu->setToolTipsVisible(true);
    m_serverSwitch->setMenu(m_serverMenu);
    m_serverSwitch->hide();
    railLayout->addWidget(m_serverSwitch, 0, Qt::AlignLeft);
    railLayout->addWidget(m_versionPicker);
    railLayout->addLayout(syncRow);
    railLayout->addWidget(m_syncProgress);
    railLayout->addWidget(m_syncHint);
    railLayout->addWidget(m_versionHint);
    railLayout->addSpacing(themeSpace(QStringLiteral("sm")));
    railLayout->addWidget(m_viewToggle);
    railLayout->addWidget(railSearch);
    railLayout->addWidget(m_timeline, 1);
    // The foot's sections fold away under one header; the profile row below them never does.
    auto *footBody = new QWidget(rail);
    auto *foot = new QVBoxLayout(footBody);
    foot->setContentsMargins(0, 0, 0, 0);
    foot->setSpacing(Theme::instance().size(QStringLiteral("rowGap"), 2));
    foot->addWidget(m_tabBar);
    QWidget *console = m_tabBar->takeCard(ConsoleTab);
    foot->addWidget(console);
    QWidget *actionsCard = m_tabBar->takeCard(ActionsTab);
    foot->addWidget(actionsCard);
    m_railFold = new RailFold(footBody, rail);
    m_railFold->setFolded(RegionLayouts::instance().railSectionsFolded(), false);
    connect(m_railFold, &RailFold::foldRequested, this, [](bool folded) { RegionLayouts::instance().setRailSectionsFolded(folded); });
    connect(&RegionLayouts::instance(), &RegionLayouts::railSectionsFoldedChanged, m_railFold,
            [this](bool folded) { m_railFold->setFolded(folded, isVisible()); });
    railLayout->addWidget(m_railFold);
    auto *presence = new PresenceButton(rail);
    presence->setTeam(m_state.presence());
    connect(&m_state, &core::RepositoryState::presenceChanged, presence, [this, presence] { presence->setTeam(m_state.presence()); });
    connect(presence, &PresenceButton::profileRequested, this, [this] { ProfileDialog(m_session, Profile::instance().activeId(), window()).exec(); });
    auto *footer = new QHBoxLayout;
    footer->setSpacing(themeSpace(QStringLiteral("xs")));
    footer->addWidget(presence, 1);
    // The rail's Tab order follows docs/ui/09 §1, not the order the widgets were made in.
    QWidget::setTabOrder(m_viewToggle, railSearch);
    QWidget::setTabOrder(railSearch, m_versionPicker);
    QWidget::setTabOrder(m_versionPicker, m_sync);
    QWidget::setTabOrder(m_sync, m_syncStop);
    QWidget::setTabOrder(m_syncStop, checkNow);
    QWidget::setTabOrder(checkNow, m_timeline);
    QWidget::setTabOrder(m_timeline, m_railFold->header());
    QWidget::setTabOrder(m_railFold->header(), m_tabBar);
    QWidget::setTabOrder(m_tabBar, console);
    QWidget::setTabOrder(console, actionsCard);
    QWidget::setTabOrder(actionsCard, presence);
    footer->addWidget(legend);
    footer->addWidget(showFolder);
    railLayout->addLayout(footer);
    // What the tutorial points at (resources/tutorial/tour.json).
    markTourAnchor(m_timeline, QStringLiteral("rail.timeline"));
    markTourAnchor(m_versionPicker, QStringLiteral("rail.versionPicker"));
    markTourAnchor(m_sync, QStringLiteral("rail.sync"));
    markTourAnchor(m_viewToggle, QStringLiteral("rail.viewToggle"));
    markTourAnchor(m_tabBar->card(PutAsideTab), QStringLiteral("rail.putAside"));
    markTourAnchor(m_tabBar->card(ReservedTab), QStringLiteral("rail.reserved"));
    markTourAnchor(m_tabBar->card(HelpTab), QStringLiteral("rail.help"));
    markTourAnchor(m_history, QStringLiteral("history.panel"));
    markTourAnchor(m_allVersions, QStringLiteral("allVersions.view"));
    markTourAnchor(m_activity, QStringLiteral("activity.view"));
    markTourAnchor(m_help, QStringLiteral("help.view"));
    markTourAnchor(m_putAside, QStringLiteral("putAside.view"));
    markTourAnchor(m_decisionNotice, QStringLiteral("notice.decision"));
    rail->setMinimumWidth(Theme::instance().size(QStringLiteral("pane.railMin"), 260));
    rail->setMaximumWidth(Theme::instance().size(QStringLiteral("pane.railMax"), 420));
    rail->setVisible(!RegionLayouts::instance().railHidden());
    connect(&RegionLayouts::instance(), &RegionLayouts::railHiddenChanged, rail, [rail](bool hidden) { rail->setVisible(!hidden); });

    auto *workspace = new QWidget(this);
    auto *workspaceLayout = new QVBoxLayout(workspace);
    workspaceLayout->setContentsMargins(themeSpace(QStringLiteral("sm")), gutter, gutter, themeSpace(QStringLiteral("sm")));
    workspaceLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    workspaceLayout->addWidget(m_visitNotice);
    workspaceLayout->addWidget(m_lockNotice);
    workspaceLayout->addWidget(m_adoptNotice);
    workspaceLayout->addWidget(m_renameNotice);
    workspaceLayout->addWidget(m_copyNotice);
    workspaceLayout->addWidget(m_templateNotice);
    workspaceLayout->addWidget(m_signInNotice);
    workspaceLayout->addWidget(m_clashNotice);
    workspaceLayout->addWidget(m_ignoreNotice);
    workspaceLayout->addWidget(m_decisionNotice);
    workspaceLayout->addWidget(m_undoNotice);
    workspaceLayout->addWidget(m_syncNotice);
    workspaceLayout->addWidget(m_screens, 1);
    workspace->setMinimumWidth(Theme::instance().size(QStringLiteral("pane.workspaceMin"), 380));
    // The side next to the rail gets the small gap; the window's edge gets the full gutter.
    const auto fitWorkspaceMargin = [workspaceLayout, gutter] {
        const RegionLayouts &layouts = RegionLayouts::instance();
        const int nearRail = layouts.railHidden() ? gutter : themeSpace(QStringLiteral("sm"));
        workspaceLayout->setContentsMargins(layouts.railOnRight() ? gutter : nearRail, gutter, layouts.railOnRight() ? nearRail : gutter,
                                            themeSpace(QStringLiteral("sm")));
    };
    fitWorkspaceMargin();
    connect(&RegionLayouts::instance(), &RegionLayouts::railHiddenChanged, workspace, fitWorkspaceMargin);
    connect(&RegionLayouts::instance(), &RegionLayouts::railSideChanged, workspace, fitWorkspaceMargin);

    auto *studio = new QSplitter(Qt::Horizontal, this);
    studio->addWidget(rail);
    studio->addWidget(workspace);
    studio->setChildrenCollapsible(false);
    studio->setStretchFactor(0, 0);
    studio->setStretchFactor(1, 1);
    studio->handle(1)->setAccessibleName(core::L(QStringLiteral("rail.resize")));
    const QByteArray split = settings.studioSplitter();
    if (split.isEmpty() || !studio->restoreState(split)) {
        // Wide enough for the section switch on one line, words and all, within the rail's limits.
        const QMargins margins = railLayout->contentsMargins();
        const int switchWidth = m_viewToggle->sizeHint().width() + margins.left() + margins.right();
        const int railWidth = std::clamp(std::max(Theme::instance().size(QStringLiteral("pane.railDefault"), 300), switchWidth),
                                         rail->minimumWidth(), rail->maximumWidth());
        studio->setSizes({railWidth, 10000});
    }
    connect(studio, &QSplitter::splitterMoved, this, [this, studio] { m_settings.setStudioSplitter(studio->saveState()); });
    // The rail on the right is the same splitter laid out right to left, so its saved sizes keep
    // their order; the two panes inside keep reading left to right.
    rail->setLayoutDirection(Qt::LeftToRight);
    workspace->setLayoutDirection(Qt::LeftToRight);
    const auto placeRail = [studio, rail](bool onRight) {
        studio->setLayoutDirection(onRight ? Qt::RightToLeft : Qt::LeftToRight);
        rail->setEdge(onRight ? Qt::LeftEdge : Qt::RightEdge);
    };
    placeRail(RegionLayouts::instance().railOnRight());
    connect(&RegionLayouts::instance(), &RegionLayouts::railSideChanged, studio, placeRail);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(studio, 1);

    // The Undo bar stays up until the person does the next thing, rather than counting to twenty and
    // vanishing while they are still reading it. Their next change is what makes it stale; loading a
    // preview or refreshing the status does not.
    connect(backend.queue(), &core::OperationQueue::operationChanging, this, [this] {
        if (m_undoNotice->isVisible() && !m_undoRunning)
            m_undoNotice->hide();
    });

    connect(&m_state, &core::RepositoryState::opened, this, &RepositoryPage::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &RepositoryPage::onStatusChanged);
    connect(&m_state, &core::RepositoryState::putAsideChanged, this, &RepositoryPage::updateTabs);

    // Look for new changes from others now and then, so the sync button can say "Get 2 new changes".
    m_checkTimer->setInterval(5 * 60 * 1000);
    connect(m_checkTimer, &QTimer::timeout, this, &RepositoryPage::checkOnline);
    m_checkTimer->start();
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState appState) {
        if (appState == Qt::ApplicationActive && m_checkTimer->remainingTime() < m_checkTimer->interval() - 60 * 1000) {
            m_checkTimer->start(); // restart the interval
            checkOnline();
        }
    });
    setAdvancedMode(settings.advancedMode());
    connect(&m_state, &core::RepositoryState::locksChanged, this, &RepositoryPage::updateReservedBadge);
    updateReservedBadge();
    showTab(m_tabBar->currentIndex());
    onOpened();
}

void RepositoryPage::setAdvancedMode(bool advanced)
{
    setConsoleAvailable(advanced);
    m_changes->setAdvancedMode(advanced);
    m_history->setAdvancedMode(advanced);
    m_allVersions->setAdvancedMode(advanced);
    m_putAside->setAdvancedMode(advanced);
}

void RepositoryPage::tidyCopies()
{
    auto candidates = std::make_shared<QStringList>();
    whenSucceeded(this, m_backend.loadTidyCandidates([candidates](const QStringList &found) { *candidates = found; }), [this, candidates] {
        if (candidates->isEmpty()) {
            QMessageBox::information(this, core::L(QStringLiteral("project.tidyCopiesTitle")), core::L(QStringLiteral("project.tidyCopiesNone")));
            return;
        }
        const auto answer = QMessageBox::question(this, core::L(QStringLiteral("project.tidyCopiesTitle")),
                                                  core::L(QStringLiteral("project.tidyCopiesQuestion"),
                                                          {{QStringLiteral("versions"), candidates->join(core::L(QStringLiteral("common.listSeparator")))}}),
                                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Yes)
            whenSucceeded(this, m_backend.forgetCopies(*candidates), [] {});
    });
}

void RepositoryPage::sharePresence()
{
    if (m_state.isOpen() && m_state.status().hasOnlineCopy() && !needsSignIn() && !wrongProfile())
        m_backend.publishPresence(PresenceTracker::instance().effective(), Profile::instance().pictureBytes(),
                                  Profile::instance().soundTag());
}

void RepositoryPage::openProjectSettings(ProjectSettingsDialog::Page page)
{
    ProjectSettingsDialog::Actions actions;
    actions.bigFiles = [this] {
        LargeFilesDialog dialog(m_backend, window());
        if (dialog.exec() == QDialog::Accepted)
            m_backend.refreshLocks();
    };
    actions.tagLists = [this](bool conventions) {
        TagListsDialog dialog(TagListsDialog::Scope::Project, conventions ? TagListsDialog::List::Conventions : TagListsDialog::List::Tags,
                              m_state.conventions(), m_state.tagDefinitions(), window());
        if (dialog.exec() != QDialog::Accepted)
            return;
        whenSucceeded(this, m_backend.saveTagLists(dialog.conventions(), dialog.tags()), [this] { loadTagLists(); });
    };
    actions.bigFileKeepDays = m_settings.bigFileKeepDays();
    ProjectSettingsDialog dialog(m_backend, m_settings.advancedMode(), std::move(actions), this);
    dialog.showPage(page);
    dialog.exec();
    m_serversLoadedFor.clear(); // servers may have been added, renamed or removed
    loadServers();
}

void RepositoryPage::loadServers()
{
    const core::RepoStatus &status = m_state.status();
    const QString key = m_state.isOpen() ? status.remoteUrl + QLatin1Char('|') + m_state.server() : QString();
    if (key == m_serversLoadedFor)
        return;
    m_serversLoadedFor = key;
    if (!m_state.isOpen() || !status.hasOnlineCopy()) {
        m_servers.clear();
        rebuildServerSwitch();
        return;
    }
    QPointer<RepositoryPage> self(this);
    m_backend.loadServers([self](const QList<core::ServerInfo> &servers) {
        if (!self)
            return;
        self->m_servers = servers;
        self->rebuildServerSwitch();
    });
}

void RepositoryPage::rebuildServerSwitch()
{
    m_serverMenu->clear();
    // One team to sync with: nothing to choose, so nothing is shown (docs/14). Backups aren't teams.
    const qsizetype teams = std::count_if(m_servers.cbegin(), m_servers.cend(), [](const core::ServerInfo &server) { return !server.copyOnly; });
    m_serverSwitch->setVisible(teams > 1);
    for (const core::ServerInfo &server : std::as_const(m_servers)) {
        if (server.copyOnly)
            continue;
        if (server.chosen)
            m_serverSwitch->setText(core::L(QStringLiteral("servers.switcher"), {{QStringLiteral("server"), server.label}}));
        QAction *pick = m_serverMenu->addAction(server.label);
        pick->setCheckable(true);
        pick->setChecked(server.chosen);
        pick->setToolTip(server.url);
        const QString remote = server.remote;
        connect(pick, &QAction::triggered, this, [this, remote, chosen = server.chosen] {
            if (!chosen)
                whenSucceeded(this, m_backend.switchServer(remote), [] {});
        });
    }
    m_serverMenu->addSeparator();
    connect(m_serverMenu->addAction(themeIcon(QStringLiteral("settings")), core::L(QStringLiteral("servers.manageMore"))), &QAction::triggered, this,
            [this] { openProjectSettings(ProjectSettingsDialog::Page::Servers); });
}

RepositoryPage::~RepositoryPage()
{
    disconnect(&m_state, nullptr, this, nullptr);
    disconnect(&PresenceTracker::instance(), nullptr, this, nullptr);
    disconnect(&Profile::instance(), nullptr, this, nullptr);
    disconnect(&RegionLayouts::instance(), nullptr, this, nullptr);
    disconnect(&NoteLinks::instance(), nullptr, this, nullptr);
    for (QObject *child : findChildren<QObject *>())
        disconnect(child, nullptr, this, nullptr);
}

void RepositoryPage::loadTagLists()
{
    if (!m_state.isOpen())
        return;
    QFile config(core::SharedRecords::settingsFile(m_state.root(), QStringLiteral("config.json")));
    const QByteArray project = config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray();
    const QByteArray central = m_settings.centralTagLists();
    const QList<core::SnapshotTag> conventions = core::ProjectConfig::conventions(project)
                                                     .value_or(core::ProjectConfig::conventions(central).value_or(core::SnapshotTags::defaults()));
    const QList<core::TagDefinition> tags = core::ProjectConfig::tags(project)
                                                .value_or(core::ProjectConfig::tags(central).value_or(core::SnapshotTags::defaultTags()));
    core::SnapshotTags::setProjectConventions(m_state.root(), conventions);
    core::setChosenVersionColors(m_state.root(), core::ProjectConfig::versionColors(project));
    m_state.setTagLists(conventions, tags);
    m_changes->refreshTags();
}

void RepositoryPage::suggestIgnoreTemplate()
{
    m_templateNotice->hide();
    if (!m_state.isOpen())
        return;
    const QDir top(m_state.root());
    const QStringList folders = top.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
    QStringList files = top.entryList(QDir::Files | QDir::Hidden);
    // An FMOD Studio project usually sits in a folder of its own beside the game's.
    for (const QString &folder : folders) {
        if (!folder.startsWith(QLatin1Char('.')))
            files.append(QDir(top.filePath(folder)).entryList({QStringLiteral("*.fspro")}, QDir::Files));
    }
    QFile ignoreList(top.filePath(QStringLiteral(".gitignore")));
    const QByteArray current = ignoreList.open(QIODevice::ReadOnly) ? ignoreList.readAll() : QByteArray();
    m_suggestedTemplate = core::IgnoreTemplates::suggestion(core::IgnoreTemplates::detect(folders, files), current,
                                                           core::IgnoreTemplates::declined(m_state.localFolder()));
    const core::IgnoreTemplate *chosen = core::IgnoreTemplates::find(m_suggestedTemplate);
    if (!chosen)
        return;
    const QString kind = core::L(QStringLiteral("ignoreTemplates.") + chosen->id);
    m_templateNotice->setText(core::L(QStringLiteral("ignoreSuggest.text"), {{QStringLiteral("kind"), kind}}));
    m_templateNotice->setToolTip(core::L(QStringLiteral("ignoreSuggest.hint"),
                                         {{QStringLiteral("lines"), core::IgnoreTemplates::missingLines(*chosen, current).join(QStringLiteral(", "))}}));
    m_templateNotice->show();
}

void RepositoryPage::onOpened()
{
    m_undoNotice->hide();
    m_wasDeciding = false;
    m_versions.clear();
    m_versionsLoadedFor.clear();
    m_tabBar->setCurrentIndex(ChangesTab);
    showTab(ChangesTab);
    loadTagLists();
    QTimer::singleShot(3000, this, &RepositoryPage::sharePresence);
    auto identity = std::make_shared<core::Identity>();
    onFinished(this, m_backend.readIdentity([identity](const core::Identity &read) { *identity = read; }),
               [this, identity] {
                   m_myEmail = identity->email;
                   Profile::instance().setIdentity(identity->name, identity->email);
               },
               [](const core::UserFacingError &) {});
    suggestIgnoreTemplate();
    // Copies of older FMOD projects left from last time go, unless FMOD Studio still shows one (docs/16).
    core::StudioLink::instance().forgetCopies(QDir(m_state.localFolder()).filePath(QStringLiteral("fmod")));
    m_lastCheckProblem.clear();
    m_projectFiles.clear();
    if (m_state.isOpen()) {
        QPointer<RepositoryPage> self(this);
        onFinished(this, m_backend.loadProjectFiles(core::ProjectSide::ThisComputer, [self](const core::ProjectFiles &files) {
            if (!self)
                return;
            self->m_projectFiles.clear();
            for (const core::ProjectFile &file : files.files)
                self->m_projectFiles.append(file.path);
        }), {}, [](const core::UserFacingError &) {});
    }
    onStatusChanged();
    if (m_state.isOpen())
        QTimer::singleShot(1500, this, &RepositoryPage::checkOnline);
}

void RepositoryPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    QPointer<RepositoryPage> self(this);
    NoteCard::setFileExists([self](const QString &path) {
        if (!self || !self->m_state.isOpen())
            return true;
        const auto known = self->m_fileThere.constFind(path);
        if (known != self->m_fileThere.constEnd())
            return *known;
        const bool there = QFileInfo::exists(core::PathUtils::absolutePath(self->m_state.root(), path));
        self->m_fileThere.insert(path, there);
        return there;
    });
}

void RepositoryPage::onStatusChanged()
{
    m_fileThere.clear();
    updateSignInNotice(); // the project may just have gone online
    reserveChangedFiles();
    // Quiet and cheap when no version moved: the look reads history only after a change (docs/17 TA-5).
    onFinished(this, m_backend.findOtherVersionChanges(), [] {}, [](const core::UserFacingError &) {});
    if (const QStringList adopted = m_state.adoptedVersions(); !adopted.isEmpty()) {
        m_state.setAdoptedVersions({});
        QStringList named = adopted.mid(0, kNamedAdoptedVersions);
        if (adopted.size() > named.size())
            named.append(core::L(QStringLiteral("changes.countMore"), {{QStringLiteral("count"), adopted.size() - named.size()}}));
        m_adoptNotice->setText(core::L(QStringLiteral("project.adoptedCopies"),
                                       {{QStringLiteral("versions"), named.join(core::L(QStringLiteral("common.listSeparator")))}}));
        m_adoptNotice->show();
    }
    if (const QStringList skipped = m_state.skippedCopies(); !skipped.isEmpty()) {
        m_state.setSkippedCopies({});
        m_copyNotice->setText(core::L(QStringLiteral("servers.copiesSkipped"),
                                      {{QStringLiteral("servers"), skipped.join(core::L(QStringLiteral("common.listSeparator")))}}));
        m_copyNotice->show();
    }
    if (const QList<core::RenameRecord> renames = m_state.followedRenames(); !renames.isEmpty()) {
        m_state.setFollowedRenames({});
        QStringList lines;
        for (const core::RenameRecord &rename : renames) {
            lines.append(core::L(QStringLiteral("project.renamedByTeammate"),
                                 {{QStringLiteral("person"), rename.byName}, {QStringLiteral("from"), rename.from}, {QStringLiteral("to"), rename.to}}));
        }
        m_renameNotice->setText(lines.join(QLatin1Char('\n')));
        m_renameNotice->show();
    }
    updateClashNotice();
    const core::RepoStatus &status = m_state.status();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5").arg(status.versionName, status.headCommit).arg(status.detached).arg(status.sharedCommit, status.versionTips);
    loadServers();
    if (m_state.isOpen() && m_state.hasStatus() && key != m_versionsLoadedFor) {
        m_versionsLoadedFor = key;
        loadTagLists();
        loadVersionList();
    }
    rebuildVersionPicker();
    updateTabs();
    updateNotices();
    updateSyncButton();
}

void RepositoryPage::showSection(const QString &name)
{
    if (name == QLatin1String("changes")) {
        m_tabBar->setCurrentIndex(ChangesTab);
        m_timeline->selectChangedFiles();
    } else if (name == QLatin1String("history")) {
        const core::Snapshot latest = m_timeline->latestSnapshot();
        if (latest.id.isEmpty())
            return;
        m_timeline->selectSnapshot(latest.id);
        m_history->showSnapshotById(latest.id);
        m_tabBar->setCurrentIndex(HistoryTab);
    } else if (name == QLatin1String("putAside")) {
        m_tabBar->setCurrentIndex(PutAsideTab);
    }
}

bool RepositoryPage::chooseSnapshotPlace(int place)
{
    const QString id = m_timeline->snapshotAtPlace(place);
    if (id.isEmpty())
        return false;
    m_timeline->selectSnapshot(id);
    m_history->showSnapshotById(id);
    m_tabBar->setCurrentIndex(HistoryTab);
    return true;
}

int RepositoryPage::chosenSnapshotPlace() const
{
    if (m_tabBar->currentIndex() != HistoryTab)
        return -1;
    const QString shown = m_history->shownSnapshotId();
    return shown.isEmpty() ? -1 : m_timeline->snapshotPlace(shown);
}

int RepositoryPage::noteCount() const
{
    int count = 0;
    for (const NoteGroup &group : m_timeline->noteGroups())
        count += int(group.notes.size());
    return count;
}

QString RepositoryPage::currentSection() const
{
    static const QStringList names{QStringLiteral("changes"), QStringLiteral("history"), QStringLiteral("allVersions"),
                                   QStringLiteral("putAside"), QStringLiteral("help"), QStringLiteral("files"),
                                   QStringLiteral("notes"), QStringLiteral("reserved"), QStringLiteral("console"),
                                   QStringLiteral("actions"), QStringLiteral("activity")};
    return names.value(m_tabBar->currentIndex());
}

void RepositoryPage::showTab(int index)
{
    // The rail follows whichever way the section was chosen: the switch says which kind of view is
    // up, and the list keeps its choice only while it is what is on screen.
    {
        const QSignalBlocker blocker(m_viewToggle);
        if (index == ChangesTab || index == HistoryTab)
            m_viewToggle->setCurrentIndex(0);
        else if (index == AllVersionsTab || index == FilesTab || index == ActivityTab)
            m_viewToggle->setCurrentIndex(index == ActivityTab ? 1 : index == AllVersionsTab ? 2 : 3);
        else
            m_viewToggle->clearCurrentIndex();
    }
    if (index < 0 || index >= m_screens->count())
        return;
    if (index == ChangesTab)
        m_timeline->selectChangedFiles();
    else if (index != HistoryTab && index != NotesTab)
        m_timeline->clearChoice();
    m_timeline->setShowPutAside(index == PutAsideTab);
    updateRailFold();
    if (index == NotesTab && !m_notesScoped)
        m_notes->showAllNotes(); // Notes in the rail's foot (or Ctrl+7) is every note
    m_screens->setCurrentIndex(index);
    // The timelines and the file tree load only while they are on screen.
    m_history->setActive(index == HistoryTab);
    m_allVersions->setActive(index == AllVersionsTab);
    m_files->setActive(index == FilesTab);
    m_activity->setActive(index == ActivityTab);
    emit sectionChanged();
}

void RepositoryPage::updateTabs()
{
    const core::RepoStatus &status = m_state.status();
    const qsizetype changed = status.shownFiles().size();
    m_tabBar->setBadge(ChangesTab, changed > 0 ? QString::number(changed) : QString(), true);
    // Work waiting to be saved is the one thing the rail should point at (docs/ui/04 §7).
    m_tabBar->setIconColor(ChangesTab, changed > 0 ? QStringLiteral("color.state.modified") : QString());

    if (status.isVisiting()) {
        m_tabBar->setTitle(HistoryTab, core::L(QStringLiteral("project.history")));
        m_tabBar->setHint(HistoryTab, core::L(QStringLiteral("project.snapshotsUpOldOneWentBack")));
    } else if (!status.versionName.isEmpty()) {
        m_tabBar->setTitle(HistoryTab, core::L(QStringLiteral("project.historyVersion"), {{QStringLiteral("version"), status.versionName}}));
        m_tabBar->setHint(HistoryTab, core::L(QStringLiteral("project.everySnapshotVersionYoure")));
    } else {
        m_tabBar->setTitle(HistoryTab, core::L(QStringLiteral("project.history")));
        m_tabBar->setHint(HistoryTab, core::L(QStringLiteral("project.everySnapshotSaved")));
    }

    m_tabBar->setBadge(AllVersionsTab, m_versions.size() > 1 ? QString::number(m_versions.size()) : QString());
    m_tabBar->setDot(PutAsideTab, m_state.putAside().isEmpty() ? QString() : core::L(QStringLiteral("rail.dot.putAside")));
    updateRailFold();
}

void RepositoryPage::updateNotices()
{
    const core::RepoStatus &status = m_state.status();
    m_visitNotice->setVisible(status.isVisiting());
    m_ignoreNotice->setVisible(!status.ignoreListChanges().isEmpty() && !status.isVisiting() && !status.needsDecisions());

    const bool deciding = status.needsDecisions();
    m_decisionNotice->setVisible(deciding);
    if (!deciding) {
        m_wasDeciding = false;
        return;
    }
    if (!m_wasDeciding)
        m_tabBar->setCurrentIndex(ChangesTab); // the files to decide about are listed there
    m_wasDeciding = true;

    const auto open = std::count_if(status.files.cbegin(), status.files.cend(),
                                    [](const core::FileChange &file) { return file.kind == core::ChangeKind::Conflicted; });
    QString text;
    if (!status.syncVersion.isEmpty())
        text = core::L(QStringLiteral("project.syncingVersionSomeoneElseChangedSame"), {{QStringLiteral("version"), status.syncVersion}});
    else if (!status.pendingBringBack.isEmpty())
        text = core::L(QStringLiteral("project.bringingWorkBackSomeFilesChanged"));
    else if (!status.bringInVersion.isEmpty())
        text = core::L(QStringLiteral("project.bringingVersionSomeFilesChangedBoth"), {{QStringLiteral("version"), status.bringInVersion}});
    else
        text = core::L(QStringLiteral("project.someFilesChangedTwoPlaces"));
    text += QLatin1Char(' ');
    text += open == 0 ? core::L(QStringLiteral("project.everythingDecidedChooseFinishComplete"))
          : open == 1 ? core::L(QStringLiteral("project.chooseWhatKeepFileMarkedBoth"))
                      : core::L(QStringLiteral("project.chooseWhatKeepCountFilesMarked"), {{QStringLiteral("count"), open}});
    m_decisionNotice->setText(text);
    m_decisionNotice->clearButtons();
    QPushButton *finish = m_decisionNotice->addButton(core::L(QStringLiteral("project.finish")));
    markTourAnchor(finish, QStringLiteral("decision.finish"));
    finish->setEnabled(open == 0);
    connect(finish, &QPushButton::clicked, this, [this] { whenSucceeded(this, m_backend.finishDecisions(), [] {}); });
    QPushButton *cancel = m_decisionNotice->addButton(core::L(QStringLiteral("project.cancelGoBack")));
    connect(cancel, &QPushButton::clicked, this, [this] {
        const auto answer = QMessageBox::question(this, core::L(QStringLiteral("project.cancelGoBackQuestion")),
                                                  core::L(QStringLiteral("project.everythingGoesBackHowBeforeStarted")),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes)
            whenSucceeded(this, m_backend.cancelDecisions(), [] {});
    });
}

void RepositoryPage::loadVersionList()
{
    if (!m_state.status().hasFirstSnapshot()) {
        m_versions.clear();
        return;
    }
    if (m_loadingVersions)
        return; // the running load is followed by another one below
    m_loadingVersions = true;
    const QString requestedFor = m_versionsLoadedFor;
    QPointer<RepositoryPage> self(this);
    onFinished(this, m_backend.loadVersions([self](const QList<core::VersionInfo> &versions) {
        if (self)
            self->m_versions = versions;
    }), [this, requestedFor] {
        m_loadingVersions = false;
        if (requestedFor != m_versionsLoadedFor) {
            loadVersionList(); // the version changed while loading
            return;
        }
        rebuildVersionPicker();
        updateTabs();
    }, [this](const core::UserFacingError &) { m_loadingVersions = false; });
}

void RepositoryPage::rebuildVersionPicker()
{
    const core::RepoStatus &status = m_state.status();
    if (!m_state.hasStatus()) {
        m_versionPicker->setPlaceholder(QString());
        m_versionPicker->setEnabled(false);
        updateVersionHint();
        return;
    }
    if (!status.hasFirstSnapshot()) {
        m_versionPicker->setPlaceholder(core::L(QStringLiteral("project.nothingSavedYet")));
        m_versionPicker->setEnabled(false);
        updateVersionHint();
        return;
    }

    QStringList names;
    for (const core::VersionInfo &version : std::as_const(m_versions))
        names.append(version.name);
    if (!status.versionName.isEmpty() && !names.contains(status.versionName))
        names.append(status.versionName); // the list is still loading
    const QHash<QString, int> colors = core::versionColors(names);

    QList<VersionPicker::Entry> entries;
    for (const QString &name : std::as_const(names)) {
        VersionPicker::Entry entry;
        entry.name = name;
        entry.color = TimelineDelegate::laneColor(colors.value(name));
        entry.current = name == status.versionName && !status.detached;
        entry.isDefault = name == QLatin1String("main") || name == QLatin1String("master");
        const auto info = std::find_if(m_versions.cbegin(), m_versions.cend(),
                                       [&name](const core::VersionInfo &version) { return version.name == name; });
        entry.online = !status.hasOnlineCopy() || (info != m_versions.cend() && !info->upstream.isEmpty());
        // The current one first, so it is where the eye lands.
        if (entry.current)
            entries.prepend(entry);
        else
            entries.append(entry);
    }
    m_versionPicker->setVersions(entries, status.isVisiting(), core::L(QStringLiteral("project.oldSnapshotLookingBack")));

    const bool deciding = status.needsDecisions();
    m_versionPicker->setEnabled(!deciding);
    m_versionPicker->setFooterEnabled(!deciding, !deciding && !status.isVisiting() && names.size() > 1, !deciding);
    m_versionPicker->setLineUpEnabled(!deciding && !status.isVisiting() && names.size() > 1);
    updateVersionHint();
}

void RepositoryPage::onVersionPicked(const QString &name)
{
    const core::RepoStatus &status = m_state.status();
    if (!name.isEmpty() && (status.detached || name != status.versionName))
        switchVersion(name);
}

void RepositoryPage::updateVersionHint()
{
    const core::RepoStatus &status = m_state.status();
    // What stands in the way is said out loud under Sync; the general "how switching works" line is
    // a hover away on the picker, so the rail keeps its room for the timeline (docs/ui/04 §4).
    QString blocker;
    if (m_state.hasStatus() && !status.hasFirstSnapshot())
        blocker = core::L(QStringLiteral("project.saveFirstSnapshotChangedFilesAfter"));
    else if (m_state.hasStatus() && status.needsDecisions())
        blocker = core::L(QStringLiteral("project.finishDecidingAboutFilesBelowFirst"));
    else if (status.isVisiting())
        blocker = core::L(QStringLiteral("project.wentBackTimePickVersionList"));
    const QString general = m_versions.size() <= 1
        ? core::L(QStringLiteral("project.wantTryIdeaWithoutChangingVersion"), {{QStringLiteral("version"), status.versionName}})
        : core::L(QStringLiteral("project.switchPickAnotherVersionListUnsaved"), {{QStringLiteral("version"), status.versionName}});
    m_versionHint->setText(blocker);
    m_versionHint->setVisible(!blocker.isEmpty());
    m_versionPicker->setToolTip(Shortcuts::tip(general, QStringLiteral("pickVersion")));
}

void RepositoryPage::rebuildBringInMenu()
{
    m_bringInMenu->clear();
    const QString current = m_state.status().versionName;
    const QHash<QString, int> colors = [this] {
        QStringList names;
        for (const core::VersionInfo &version : std::as_const(m_versions))
            names.append(version.name);
        return core::versionColors(names);
    }();
    for (const core::VersionInfo &version : std::as_const(m_versions)) {
        if (version.isCurrent || version.onlyOnline)
            continue;
        QAction *action = m_bringInMenu->addAction(colorDot(TimelineDelegate::laneColor(colors.value(version.name))),
                                                   core::L(QStringLiteral("project.versionIntoVersionMore"), {{QStringLiteral("version"), version.name}, {QStringLiteral("version2"), current}}));
        connect(action, &QAction::triggered, this, [this, name = version.name] { bringIn(name); });
    }
    if (m_bringInMenu->isEmpty())
        m_bringInMenu->addAction(core::L(QStringLiteral("project.noOtherVersionsYet")))->setEnabled(false);
    // Another server's versions: the deliberate way two teams' work meets (docs/14).
    for (const core::ServerInfo &server : std::as_const(m_servers)) {
        if (server.chosen || server.versions.isEmpty())
            continue;
        if (!m_bringInMenu->actions().isEmpty() && !m_bringInMenu->actions().constLast()->isSeparator())
            m_bringInMenu->addSeparator();
        QMenu *from = m_bringInMenu->addMenu(themeIcon(QStringLiteral("server")), core::L(QStringLiteral("servers.bringInFrom"), {{QStringLiteral("server"), server.label}}));
        from->setToolTipsVisible(true);
        from->menuAction()->setToolTip(core::L(QStringLiteral("servers.bringInFromHint"), {{QStringLiteral("server"), server.label}}));
        for (const QString &version : server.versions) {
            const QString shown = core::L(QStringLiteral("servers.versionOnServer"), {{QStringLiteral("server"), server.label}, {QStringLiteral("version"), version}});
            QAction *action = from->addAction(core::L(QStringLiteral("project.versionIntoVersionMore"), {{QStringLiteral("version"), shown}, {QStringLiteral("version2"), current}}));
            connect(action, &QAction::triggered, this, [this, source = core::Servers::joinSource(server.remote, version), shown] { bringIn(source, shown); });
        }
    }
}

void RepositoryPage::rebuildMoreMenu()
{
    m_moreMenu->clear();
    const core::RepoStatus &status = m_state.status();
    const QString current = status.detached ? QString() : status.versionName;

    QAction *rename = m_moreMenu->addAction(current.isEmpty() ? core::L(QStringLiteral("project.renameVersionMore2"))
                                                              : core::L(QStringLiteral("project.renameVersionMore"), {{QStringLiteral("version"), current}}));
    rename->setEnabled(!current.isEmpty());
    connect(rename, &QAction::triggered, this, &RepositoryPage::renameCurrentVersion);

    if (!current.isEmpty())
        addVersionColorMenu(*m_moreMenu, current);

    QAction *projectSettings = m_moreMenu->addAction(themeIcon(QStringLiteral("settings")), core::L(QStringLiteral("project.settingsMore")));
    projectSettings->setToolTip(core::L(QStringLiteral("project.settingsHint")));
    connect(projectSettings, &QAction::triggered, this, [this] { openProjectSettings(); });

    QMenu *undoMenu = m_moreMenu->addMenu(core::L(QStringLiteral("project.undoMenu")));
    undoMenu->setIcon(themeIcon(QStringLiteral("undo")));
    connect(undoMenu, &QMenu::aboutToShow, this, [this, undoMenu] {
        undoMenu->clear();
        fillUndoMenu(*undoMenu, false);
    });

    QAction *tidy = m_moreMenu->addAction(core::L(QStringLiteral("project.tidyCopiesMore")));
    tidy->setToolTip(core::L(QStringLiteral("project.tidyCopiesHint")));
    connect(tidy, &QAction::triggered, this, &RepositoryPage::tidyCopies);

    // What changes the online copy for everyone is offered in Advanced mode only, behind a warning.
    if (m_settings.advancedMode() && status.hasOnlineCopy() && !current.isEmpty()) {
        m_moreMenu->addSeparator();
        QAction *mineFirst = m_moreMenu->addAction(themeIcon(QStringLiteral("sync")), core::L(QStringLiteral("project.syncMineFirstMore")));
        mineFirst->setToolTip(core::L(QStringLiteral("project.syncMineFirstHint")));
        connect(mineFirst, &QAction::triggered, this, [this, current] { confirmAndOverwriteOnline(this, m_backend, current, true); });
        QAction *replace = m_moreMenu->addAction(themeIcon(QStringLiteral("warning")), core::L(QStringLiteral("project.replaceOnlineMore")));
        replace->setToolTip(core::L(QStringLiteral("project.replaceOnlineHint")));
        connect(replace, &QAction::triggered, this, [this, current] { confirmAndOverwriteOnline(this, m_backend, current, false); });
    }

    m_moreMenu->addSeparator();
    QMenu *remove = m_moreMenu->addMenu(core::L(QStringLiteral("project.deleteVersion")));
    remove->setToolTipsVisible(true);
    for (const core::VersionInfo &version : std::as_const(m_versions)) {
        if (version.isCurrent || version.onlyOnline)
            continue;
        QAction *del = remove->addAction(version.name);
        del->setEnabled(version.isMergedIntoCurrent);
        del->setToolTip(version.isMergedIntoCurrent
                            ? core::L(QStringLiteral("project.everythingAlreadyPartVersionNothingLost"), {{QStringLiteral("version"), current}})
                            : core::L(QStringLiteral("project.hasSnapshotsArentVersionYetBring"), {{QStringLiteral("version"), current}}));
        connect(del, &QAction::triggered, this, [this, name = version.name] { confirmDeleteVersion(name); });
    }
    if (remove->isEmpty())
        remove->addAction(core::L(QStringLiteral("project.noOtherVersions")))->setEnabled(false);
}

void RepositoryPage::bringIn(const QString &name, const QString &shownName)
{
    const QString current = m_state.status().versionName;
    BringInDialog dialog(m_backend, name, current, this, shownName);
    if (dialog.exec() == QDialog::Accepted)
        whenSucceeded(this, m_backend.bringInVersion(name), [] {});
}

void RepositoryPage::lineUp(const QStringList &ticked)
{
    const core::RepoStatus &status = m_state.status();
    if (status.isVisiting() || status.versionName.isEmpty())
        return;
    LineUpDialog dialog(m_versions, status.versionName, ticked, status.hasOnlineCopy(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QStringList chosen = dialog.chosen();
    std::optional<bool> upload = !status.hasOnlineCopy() || !m_settings.askBeforeLineUpUpload() ? std::optional<bool>(true) : askLineUpUpload(chosen);
    if (upload)
        whenSucceeded(this, m_backend.lineUpVersions(chosen, *upload), [] {});
}

std::optional<bool> RepositoryPage::askLineUpUpload(const QStringList &versions)
{
    QStringList quoted;
    for (const QString &version : versions)
        quoted.append(QLatin1Char('"') + version + QLatin1Char('"'));
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("lineUp.uploadTitle")),
                    core::L(QStringLiteral("lineUp.uploadQuestion"), {{QStringLiteral("versions"), QLocale().createSeparatedList(quoted)}}),
                    QMessageBox::Cancel, this);
    QPushButton *now = box.addButton(core::L(QStringLiteral("lineUp.uploadNow")), QMessageBox::AcceptRole);
    QPushButton *always = box.addButton(core::L(QStringLiteral("lineUp.uploadAlways")), QMessageBox::AcceptRole);
    QPushButton *here = box.addButton(core::L(QStringLiteral("lineUp.keepHere")), QMessageBox::RejectRole);
    box.setDefaultButton(now);
    box.exec();
    if (box.clickedButton() == always)
        m_settings.setAskBeforeLineUpUpload(false);
    if (box.clickedButton() == now || box.clickedButton() == always)
        return true;
    if (box.clickedButton() == here)
        return false;
    return std::nullopt;
}

void RepositoryPage::switchVersion(const QString &name)
{
    const QString previous = m_state.status().isVisiting() ? QString() : m_state.status().versionName;
    showSwitching(name);
    onFinished(this, m_backend.switchVersion(name), [this, name, previous] {
        if (previous.isEmpty())
            return;
        showUndo(core::L(QStringLiteral("project.youreNowWorkingNameUnsavedWork"), {{QStringLiteral("name"), name}, {QStringLiteral("previousVersion"), previous}}),
                 [this, previous] {
                     showSwitching(previous);
                     onFinished(this, m_backend.switchVersion(previous), [] {}, [this](const core::UserFacingError &error) {
                         endSwitching();
                         if (error.isError())
                             ErrorDialog::showError(error, this);
                     });
                 });
    }, [this](const core::UserFacingError &error) {
        endSwitching();
        if (error.isError())
            ErrorDialog::showError(error, this);
    });
}

void RepositoryPage::showSwitching(const QString &version)
{
    m_timeline->beginSwitch(version);
    m_history->beginSwitch(version);
    m_allVersions->beginSwitch(version);
}

void RepositoryPage::endSwitching()
{
    m_timeline->endSwitch();
    m_history->endSwitch();
    m_allVersions->endSwitch();
}

void RepositoryPage::startNewVersion()
{
    const bool visiting = m_state.status().isVisiting();
    const QString name = VersionNameDialog::ask(this, core::L(QStringLiteral("project.startNewVersion")),
        visiting ? core::L(QStringLiteral("project.keepWorkingOldSnapshotNewVersion"))
                 : core::L(QStringLiteral("project.newVersionStartsWhereNowKeeps"), {{QStringLiteral("version"), m_state.status().versionName}}),
        QStringLiteral("new-version"), core::L(QStringLiteral("project.startVersion")));
    if (!name.isEmpty())
        whenSucceeded(this, m_backend.createVersion(name), [] {});
}

void RepositoryPage::renameCurrentVersion()
{
    renameVersionNamed(m_state.status().versionName);
}

void RepositoryPage::renameVersionNamed(const QString &version)
{
    const QString name = VersionNameDialog::ask(this, core::L(QStringLiteral("project.renameVersion")), core::L(QStringLiteral("project.newNameVersion"), {{QStringLiteral("version"), version}}), version,
                                                core::L(QStringLiteral("project.rename")));
    if (name.isEmpty())
        return;
    QPointer<RepositoryPage> self(this);
    onFinished(this, m_backend.renameVersion(version, name), [] {}, [self, version, name](const core::UserFacingError &error) {
        if (!self || !error.isError())
            return;
        if (error.id == QLatin1StringView("guard_renameMainOnline") && self->renameMainOnHost(version, name))
            return;
        ErrorDialog::showError(error, self);
    });
}

bool RepositoryPage::renameMainOnHost(const QString &version, const QString &name)
{
    HostSession *account = onlineSession();
    if (!account || !account->isSignedIn())
        return false;
    const QString repository = account->host().repositoryFromUrl(m_state.status().remoteUrl);
    const std::unique_ptr<core::IHostApi> api = account->api();
    if (repository.isEmpty() || !api)
        return false;
    const QString clean = core::VersionNames::fromUserText(name);
    const QString host = account->host().displayName();
    QMessageBox ask(QMessageBox::Question, core::L(QStringLiteral("project.renameMainTitle"), {{QStringLiteral("host"), host}}),
                    core::L(QStringLiteral("project.renameMainQuestion"),
                            {{QStringLiteral("version"), version}, {QStringLiteral("name"), clean}, {QStringLiteral("host"), host}}),
                    QMessageBox::NoButton, this);
    QPushButton *rename = ask.addButton(core::L(QStringLiteral("project.renameMainOnHost"), {{QStringLiteral("host"), host}}), QMessageBox::AcceptRole);
    ask.addButton(QMessageBox::Cancel);
    ask.exec();
    if (ask.clickedButton() != rename)
        return true;
    QPointer<RepositoryPage> self(this);
    api->renameBranch(repository, version, clean, this, [self, version, name, host](const core::HostError &error) {
        if (!self)
            return;
        if (error.isError()) {
            QMessageBox::warning(self, core::L(QStringLiteral("project.renameMainTitle"), {{QStringLiteral("host"), host}}),
                                 core::L(QStringLiteral("project.renameMainFailed"), {{QStringLiteral("host"), host}, {QStringLiteral("reason"), error.message}}));
            return;
        }
        whenSucceeded(self, self->m_backend.renameVersion(version, name), [] {});
    });
    return true;
}

HostSession *RepositoryPage::onlineSession() const
{
    return m_state.isOpen() ? Profile::instance().connections().forRemote(m_state.status().remoteUrl) : nullptr;
}

void RepositoryPage::addVersionColorMenu(QMenu &menu, const QString &name)
{
    QMenu *colour = menu.addMenu(core::L(QStringLiteral("project.versionColorMenu"), {{QStringLiteral("version"), name}}));
    colour->setToolTipsVisible(true);
    colour->menuAction()->setToolTip(core::L(QStringLiteral("project.versionColorHint")));
    const int chosen = core::ProjectConfig::versionColors([this] {
        QFile config(core::SharedRecords::settingsFile(m_state.root(), QStringLiteral("config.json")));
        return config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray();
    }()).value(name, -1);
    QAction *automatic = colour->addAction(core::L(QStringLiteral("project.versionColorAuto")));
    automatic->setCheckable(true);
    automatic->setChecked(chosen < 0);
    connect(automatic, &QAction::triggered, this, [this, name] {
        whenSucceeded(this, m_backend.saveVersionColor(name, -1), [this] { loadTagLists(); });
    });
    colour->addSeparator();
    for (int index = 0; index < core::kTimelineGoneColor; ++index) {
        QAction *swatch = colour->addAction(colorDot(TimelineDelegate::laneColor(index)), QString());
        swatch->setCheckable(true);
        swatch->setChecked(chosen == index);
        connect(swatch, &QAction::triggered, this, [this, name, index] {
            whenSucceeded(this, m_backend.saveVersionColor(name, index), [this] { loadTagLists(); });
        });
    }
}

void RepositoryPage::confirmDeleteVersion(const QString &name)
{
    const QString current = m_state.status().versionName;
    const auto answer = QMessageBox::question(this, core::L(QStringLiteral("project.deleteVersionQuestion")),
        core::L(QStringLiteral("project.deleteNameEverythingAlreadyPartVersion"), {{QStringLiteral("name"), name}, {QStringLiteral("version"), current}}),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer == QMessageBox::Yes)
        whenSucceeded(this, m_backend.deleteVersion(name), [this] {
            m_versionsLoadedFor.clear();
            onStatusChanged();
        });
}

void RepositoryPage::showVersionMenu(const QString &name, const QPoint &globalPosition)
{
    const core::RepoStatus &status = m_state.status();
    const QString current = status.detached ? QString() : status.versionName;
    const auto local = std::find_if(m_versions.cbegin(), m_versions.cend(), [&name](const core::VersionInfo &version) {
        return version.name == name;
    });
    const bool isLocal = local != m_versions.cend() && !local->onlyOnline;
    const bool isCurrent = name == current;

    // Actions that open a window run once the list has closed, so the window is not hidden behind it.
    std::function<void()> then;
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    if (!isCurrent) {
        QAction *switchTo = menu.addAction(themeIcon(QStringLiteral("switch-to")), core::L(QStringLiteral("project.switchToVersionMenu"), {{QStringLiteral("version"), name}}));
        connect(switchTo, &QAction::triggered, this, [&then, this, name] { then = [this, name] { switchVersion(name); }; });
        if (isLocal && !current.isEmpty()) {
            QAction *bringInAction = menu.addAction(themeIcon(QStringLiteral("bring-in")), core::L(QStringLiteral("project.bringInVersionMenu"), {{QStringLiteral("version"), name}, {QStringLiteral("version2"), current}}));
            connect(bringInAction, &QAction::triggered, this, [&then, this, name] { then = [this, name] { bringIn(name); }; });
        }
        if (!current.isEmpty()) {
            QAction *lineUpAction = menu.addAction(themeIcon(QStringLiteral("line-up")), core::L(QStringLiteral("project.lineUpWithMenu"), {{QStringLiteral("version"), name}, {QStringLiteral("version2"), current}}));
            connect(lineUpAction, &QAction::triggered, this, [&then, this, name] { then = [this, name] { lineUp({name}); }; });
        }
        menu.addSeparator();
    }
    if (isLocal) {
        QAction *rename = menu.addAction(themeIcon(QStringLiteral("rename")), core::L(QStringLiteral("project.renameVersionMore"), {{QStringLiteral("version"), name}}));
        connect(rename, &QAction::triggered, this, [&then, this, name] { then = [this, name] { renameVersionNamed(name); }; });
        addVersionColorMenu(menu, name);
    }
    if (isLocal && !isCurrent && name != status.visitReturnVersion) {
        menu.addSeparator();
        QAction *del = menu.addAction(themeIcon(QStringLiteral("discard")), core::L(QStringLiteral("project.deleteVersionMenu"), {{QStringLiteral("version"), name}}));
        del->setEnabled(local->isMergedIntoCurrent);
        del->setToolTip(local->isMergedIntoCurrent
                            ? core::L(QStringLiteral("project.everythingAlreadyPartVersionNothingLost"), {{QStringLiteral("version"), current}})
                            : core::L(QStringLiteral("project.hasSnapshotsArentVersionYetBring"), {{QStringLiteral("version"), current}}));
        connect(del, &QAction::triggered, this, [&then, this, name] { then = [this, name] { confirmDeleteVersion(name); }; });
    }
    if (menu.isEmpty())
        return;
    menu.exec(globalPosition);
    if (then) {
        m_versionPicker->closePopup();
        then();
    }
}

void RepositoryPage::updateSyncButton()
{
    using Action = core::SyncAdvice::Action;
    using Blocker = core::SyncAdvice::Blocker;
    const core::SyncAdvice advice = core::adviseSync(m_state.status());
    QString reason;
    if (advice.blocker == Blocker::Visiting)
        reason = core::ErrorCatalog::wording(QStringLiteral("guard_returnBeforeSyncing"), QStringLiteral("title"), {});
    else if (advice.blocker == Blocker::Deciding)
        reason = core::ErrorCatalog::wording(QStringLiteral("guard_decisionsWaiting"), QStringLiteral("title"), {});
    m_syncHint->setText(reason);
    m_syncHint->setVisible(!reason.isEmpty() && !m_syncing);
    if (m_syncing || m_showingDone)
        return; // the button is telling the sync's own story until it ends
    QString label;
    QString tip;
    QString icon;
    switch (advice.action) {
    case Action::None:
        label = core::L(QStringLiteral("project.publish"));
        icon = QStringLiteral("publish");
        break;
    case Action::PublishProject:
        label = core::L(QStringLiteral("project.publishGithubMore"));
        tip = core::L(QStringLiteral("project.putProjectOnlineItsBackedUp"));
        icon = QStringLiteral("publish");
        break;
    case Action::PublishVersion:
        label = core::L(QStringLiteral("project.publishVersion"));
        tip = core::L(QStringLiteral("project.versionOnlyComputerFarUploadOthers"));
        icon = QStringLiteral("publish");
        break;
    case Action::Upload:
        label = advice.toUpload == 1 ? core::L(QStringLiteral("project.publishSnapshot")) : core::L(QStringLiteral("project.publishOutgoingSnapshots"), {{QStringLiteral("outgoing"), advice.toUpload}});
        tip = core::L(QStringLiteral("project.uploadSnapshotsSavedTeamGets"));
        icon = QStringLiteral("publish");
        break;
    case Action::Download:
        label = advice.toDownload == 1 ? core::L(QStringLiteral("project.getNewChange")) : core::L(QStringLiteral("project.getIncomingNewChanges"), {{QStringLiteral("incoming"), advice.toDownload}});
        tip = core::L(QStringLiteral("project.othersSavedNewSnapshotsOnlineGet"));
        icon = QStringLiteral("get");
        break;
    case Action::Both:
        label = core::L(QStringLiteral("project.syncGetIncomingPublishOutgoing"), {{QStringLiteral("incoming"), advice.toDownload}, {QStringLiteral("outgoing"), advice.toUpload}});
        tip = core::L(QStringLiteral("project.firstTeamsNewSnapshotsComeYours"));
        icon = QStringLiteral("sync");
        break;
    case Action::UpToDate:
        if (!m_lastCheckProblem.isEmpty()) {
            label = core::L(QStringLiteral("project.couldntCheckOnline"));
            tip = core::L(QStringLiteral("project.couldntCheckOnlineHint"));
            icon = QStringLiteral("error");
            break;
        }
        label = core::L(QStringLiteral("project.upDate"));
        tip = core::L(QStringLiteral("project.everythingSavedOnlineHaveEveryonesChanges"));
        icon = QStringLiteral("up-to-date");
        break;
    }
    // The picture says the same thing as the words, so the button reads at a glance and still reads
    // for someone who can't tell the colours apart (docs/07).
    m_sync->setIconName(icon);
    // Once everything is up to date the button stops shouting; it still checks when pressed.
    m_sync->setVariant(advice.action == Action::UpToDate && m_lastCheckProblem.isEmpty() ? PillButton::Variant::Secondary
                                                                                          : PillButton::Variant::Primary);
    switch (advice.blocker) {
    case Blocker::None:
        break;
    case Blocker::NoSnapshot:
        tip = core::L(QStringLiteral("project.saveFirstSnapshotPublish"));
        break;
    case Blocker::Visiting:
        tip = core::L(QStringLiteral("project.youreLookingOldSnapshotReturnLatest"));
        break;
    case Blocker::Deciding:
        tip = core::L(QStringLiteral("project.decideAboutFilesChangedTwoPlaces"));
        break;
    }
    if (m_state.status().hasUnsavedChanges() && advice.enabled())
        tip += QLatin1Char('\n') + core::L(QStringLiteral("project.unsavedChangesStayComputerUntilSave"));
    if (!m_lastCheckProblem.isEmpty() && advice.enabled())
        tip += QLatin1Char('\n') + core::L(QStringLiteral("project.lastCheckNewChangesDidntWork"), {{QStringLiteral("problem"), m_lastCheckProblem}});
    if (!m_aheadWords.isEmpty() && !m_syncing)
        tip += QLatin1Char('\n') + m_aheadWords;
    // Online on GitHub but not signed in: nothing online works until then, and the bar above says so.
    const bool signedOut = needsSignIn() || wrongProfile();
    if (wrongProfile())
        tip = core::L(QStringLiteral("project.otherProfileHint"));
    else if (signedOut)
        tip = core::L(QStringLiteral("project.signInFirstHint"),
                      {{QStringLiteral("host"), core::Host::forRemote(m_state.status().remoteUrl).displayName()}});
    m_sync->setText(label);
    m_sync->setToolTip(Shortcuts::tip(tip, QStringLiteral("sync")));
    m_sync->setEnabled(advice.enabled() && !signedOut);
    m_history->setSync(label, icon, advice.enabled(), Shortcuts::tip(tip, QStringLiteral("sync")));
}

void RepositoryPage::onSyncClicked()
{
    const core::RepoStatus &status = m_state.status();
    if (core::adviseSync(status).action == core::SyncAdvice::Action::PublishProject) {
        PublishDialog dialog(m_backend, Profile::instance().connections(), this);
        dialog.exec();
        return;
    }
    if (HostSession *account = onlineSession(); account && !account->isSignedIn()
        && !SignInDialog::ensureSignedIn(*account, this, core::L(QStringLiteral("project.signInToSync"), {{QStringLiteral("host"), account->host().displayName()}}))) {
        return;
    }
    startSync();
}

void RepositoryPage::startSync()
{
    core::GitOperation *operation = m_backend.sync();
    m_syncing = operation;
    m_syncNotice->hide();
    m_syncHint->hide();
    connect(operation, &core::GitOperation::stageChanged, this, [this](const QString &stage, int count) {
        showSyncStage(stage, count, -1);
    });
    connect(operation, &core::GitOperation::progress, this, [this](int percent, const QString &) {
        showSyncStage(m_syncStage, m_syncCount, percent);
    });
    onFinished(this, operation, [this] {
        m_lastCheckProblem.clear();
        const bool deciding = m_state.status().needsDecisions();
        endSyncDisplay();
        loadVersionList();
        if (deciding) {
            m_tabBar->setCurrentIndex(ChangesTab);
            updateSyncButton();
            return;
        }
        // Uploaded: the files reserved while working go back to the team (docs/17 TA-3).
        onFinished(this, m_backend.giveBackAutoReserved(), [] {}, [](const core::UserFacingError &) {});
        // Information, not animation: shown for its 1.5 s even with animations off (docs/ui/08 §1).
        m_showingDone = true;
        m_sync->setIconName(QStringLiteral("check"));
        m_sync->setText(core::L(QStringLiteral("project.upDate")));
        QTimer::singleShot(1500, this, [this] {
            m_showingDone = false;
            updateSyncButton();
        });
    }, [this, operation](const core::UserFacingError &error) {
        const bool stopped = operation && static_cast<core::ScriptedGitOperation *>(operation)->wasCancelled();
        endSyncDisplay();
        updateSyncButton();
        if (stopped) {
            m_syncNotice->setText(core::L(QStringLiteral("sync.stopped")));
            m_syncNotice->clearButtons();
            connect(m_syncNotice->addButton(core::L(QStringLiteral("project.ok"))), &QPushButton::clicked, m_syncNotice, &QWidget::hide);
            m_syncNotice->show();
            return;
        }
        if (offerBigFileStorage(error))
            return; // the offer was taken: the files are stored separately and the upload ran again
        if (error.id == QLatin1StringView("guard_versionGoneOnline")) {
            m_syncNotice->setText(error.message());
            m_syncNotice->clearButtons();
            connect(m_syncNotice->addButton(core::L(QStringLiteral("sync.uploadAgain"))), &QPushButton::clicked, this, [this] {
                m_syncNotice->hide();
                whenSucceeded(this, m_backend.uploadVersionAgain(), [] {});
            });
            connect(m_syncNotice->addButton(core::L(QStringLiteral("sync.keepHere"))), &QPushButton::clicked, m_syncNotice, &QWidget::hide);
            m_syncNotice->show();
            return;
        }
        if (error.kind == core::UserFacingError::Kind::NetworkUnavailable) {
            m_syncNotice->setText(core::L(QStringLiteral("sync.offline")));
            m_syncNotice->clearButtons();
            connect(m_syncNotice->addButton(core::L(QStringLiteral("project.ok"))), &QPushButton::clicked, m_syncNotice, &QWidget::hide);
            m_syncNotice->show();
            return;
        }
        if (error.isError())
            ErrorDialog::showError(error, this);
    });
    showSyncStage(QStringLiteral("preparing"), 0, -1);
}

void RepositoryPage::showSyncStage(const QString &stage, int count, int percent)
{
    if (!m_syncing)
        return;
    m_syncStage = stage;
    m_syncCount = count;
    m_sync->setText(stageText(stage, count, percent));
    m_sync->setIconName(stage == QLatin1StringView("uploading") ? QStringLiteral("publish") : QStringLiteral("sync"));
    m_sync->setEnabled(false);
    const bool stoppable = stage == QLatin1StringView("checking") || stage == QLatin1StringView("uploading")
        || stage == QLatin1StringView("retrying");
    m_syncStop->setVisible(stoppable);
    m_syncProgress->setProgress(percent >= 0 ? percent / 100.0 : -1.0);
    m_syncProgress->show();
}

void RepositoryPage::endSyncDisplay()
{
    m_syncing.clear();
    m_syncStage.clear();
    m_syncCount = 0;
    m_syncStop->hide();
    m_syncProgress->stop();
    m_syncProgress->hide();
}

// The upload was refused because a file is too big to sit inside a snapshot. Offer to store that
// kind of file alongside the project instead, and upload again, rather than leaving the person with
// a wall of git output they can do nothing about.
bool RepositoryPage::offerBigFileStorage(const core::UserFacingError &error)
{
    if (!core::BigFiles::isTooBig(error.details))
        return false;
    // git names the files it refused in its answer, which the error carries as its details.
    const core::BigFileFix fix = core::BigFiles::fixFor(core::BigFiles::refusedFiles(error.details), {});
    if (fix.isEmpty())
        return false;
    if (!BigFileOfferDialog::offer(m_backend, BigFileOfferDialog::Moment::AfterRefused, fix, this))
        return false;
    startSync();
    return true;
}

void RepositoryPage::updateClashNotice()
{
    const QList<core::OnlineClash> &clashes = m_state.onlineClashes();
    const core::RepoStatus &status = m_state.status();
    QStringList paths;
    for (const core::OnlineClash &clash : clashes)
        paths.append(clash.path);
    if (clashes.isEmpty() || status.behindCount == 0 || status.needsDecisions() || paths == m_dismissedClashes) {
        m_clashNotice->hide();
        return;
    }
    m_dismissedClashes.clear();

    const QLocale locale;
    QStringList lines;
    for (const core::OnlineClash &clash : clashes) {
        const QString person = clash.person.isEmpty() ? core::L(QStringLiteral("common.someoneElse")) : clash.person;
        lines.append(core::L(clash.unsaved ? QStringLiteral("clash.lineUnsaved") : QStringLiteral("clash.lineUnpublished"),
                             {{QStringLiteral("file"), clash.path}, {QStringLiteral("person"), person},
                              {QStringLiteral("when"), locale.toString(clash.when, QLocale::ShortFormat)}}));
    }
    const core::OnlineClash &first = clashes.constFirst();
    if (clashes.size() == 1) {
        const QString person = first.person.isEmpty() ? core::L(QStringLiteral("common.someoneElse")) : first.person;
        m_clashNotice->setText(core::L(QStringLiteral("clash.one"), {{QStringLiteral("person"), person},
                                                                     {QStringLiteral("file"), QFileInfo(first.path).fileName()}}));
    } else {
        constexpr int kNamed = 3;
        QStringList names;
        for (const core::OnlineClash &clash : clashes.mid(0, kNamed))
            names.append(QFileInfo(clash.path).fileName());
        m_clashNotice->setText(core::Ln(QStringLiteral("clash.many"), int(clashes.size()),
                                        {{QStringLiteral("files"), names.join(core::L(QStringLiteral("common.listSeparator")))}}));
    }
    m_clashNotice->setToolTip(lines.join(QLatin1Char('\n')));
    m_clashNotice->show();
}

bool RepositoryPage::wrongProfile() const
{
    if (!m_state.isOpen())
        return false;
    const core::Host host = core::Host::forRemote(m_state.status().remoteUrl);
    return host.isValid() && !Profile::instance().connections().allows(host);
}

bool RepositoryPage::needsSignIn() const
{
    if (!m_state.isOpen() || wrongProfile())
        return false;
    const QString &remoteUrl = m_state.status().remoteUrl;
    if (core::GitCredentials::needsSignIn(remoteUrl))
        return true;
    return !onlineSession() && core::Host::isKnownSite(remoteUrl) && core::Host::forRemote(remoteUrl).isValid();
}

core::Host RepositoryPage::unconnectedServer() const
{
    if (!m_state.isOpen() || onlineSession() || wrongProfile())
        return {};
    const QString &remoteUrl = m_state.status().remoteUrl;
    const core::Host host = core::Host::isKnownSite(remoteUrl) ? core::Host() : core::Host::forRemote(remoteUrl);
    return host.isValid() && !core::declinedServers(m_state.localFolder()).contains(host.id()) ? host : core::Host();
}

void RepositoryPage::updateSignInNotice()
{
    const bool otherProfile = wrongProfile();
    const bool signIn = needsSignIn();
    const core::Host server = signIn ? core::Host() : unconnectedServer();
    m_declineServerButton->setVisible(!otherProfile && !signIn && server.isValid());
    if (otherProfile) {
        const core::Host host = core::Host::forRemote(m_state.status().remoteUrl);
        const bool gitHubProfile = Profile::instance().connections().kind() == core::ProfileKind::GitHub;
        m_signInNotice->setText(core::L(gitHubProfile ? QStringLiteral("project.otherProfileGitHub") : QStringLiteral("project.otherProfileGitLab"),
                                        {{QStringLiteral("host"), host.displayName()}}));
        m_signInNotice->setIconName(QStringLiteral("switch-profile"));
        m_signInButton->setText(core::L(QStringLiteral("project.otherProfileButton")));
        m_signInNotice->setVisible(true);
        return;
    }
    if (signIn) {
        const HostSession *account = onlineSession();
        const core::Host host = account ? account->host() : core::Host::forRemote(m_state.status().remoteUrl);
        m_signInNotice->setText(core::L(QStringLiteral("project.signInNotice"), {{QStringLiteral("host"), host.displayName()}}));
        m_signInNotice->setIconName(host.iconName());
        m_signInButton->setText(core::L(QStringLiteral("project.signInButton")));
    } else if (server.isValid()) {
        m_signInNotice->setText(core::L(QStringLiteral("project.connectServerNotice"), {{QStringLiteral("host"), server.displayName()}}));
        m_signInNotice->setIconName(QStringLiteral("gitlab"));
        m_signInButton->setText(core::L(QStringLiteral("project.connectServerButton")));
    }
    m_signInNotice->setVisible(signIn || server.isValid());
}

void RepositoryPage::signInToProjectHost()
{
    if (wrongProfile()) {
        Profile::instance().requestPicker(); // another profile syncs this project
        return;
    }
    const QString reason = core::L(QStringLiteral("project.signInReason"));
    if (HostSession *account = onlineSession()) {
        SignInDialog::ensureSignedIn(*account, this, reason);
        return;
    }
    Connections &connections = Profile::instance().connections();
    std::optional<core::Host> host = core::Host::forRemote(m_state.status().remoteUrl);
    if (!host->isValid())
        return;
    if (!core::Host::isKnownSite(m_state.status().remoteUrl)) {
        // Only a guess from the address: the person says what kind of server it is and how to sign in.
        host = ConnectServerDialog::ask([&connections](const QString &id) { return connections.forHost(id) != nullptr; }, this,
                                        host->address(), connections.kind() == core::ProfileKind::GitLab);
        if (!host)
            return;
    }
    HostSession &session = connections.addGitLab(*host);
    SignInDialog::ensureSignedIn(session, this, reason);
    if (!session.isSignedIn() && session.signedOutLogin().isEmpty())
        connections.removeGitLab(host->id()); // never signed in: nothing to keep
}

void RepositoryPage::checkOnline()
{
    const core::RepoStatus &status = m_state.status();
    if (!m_state.isOpen() || !status.hasOnlineCopy() || status.needsDecisions() || needsSignIn() || wrongProfile())
        return;
    m_backend.refreshLocks(); // who is working on which big file; quiet, never shows an error
    // Quiet: problems only show up in the sync button's tooltip.
    onFinished(this, m_backend.checkOnline(), [this] {
        m_lastCheckProblem.clear();
        updateSyncButton();
        loadVersionList();
        downloadBigFilesAhead();
        clearOldBigFilesWhenDue();
    }, [this](const core::UserFacingError &error) {
        m_lastCheckProblem = error.title();
        updateSyncButton();
    });
}

void RepositoryPage::reserveChangedFiles()
{
    const core::RepoStatus &status = m_state.status();
    if (!status.hasOnlineCopy() || status.files.isEmpty() || needsSignIn() || wrongProfile())
        return;
    // Quiet: a file that couldn't be reserved shows as somebody else's, or not at all.
    onFinished(this, m_backend.reserveChangedFiles(), [] {}, [](const core::UserFacingError &) {});
}

void RepositoryPage::clearOldBigFilesWhenDue()
{
    if (!m_settings.clearOldBigFiles() || m_syncing)
        return;
    // Quiet: a clearing that couldn't reach the server tries again after the next check.
    onFinished(this, m_backend.clearOldBigFiles(m_settings.bigFileKeepDays(), true), [] {}, [](const core::UserFacingError &) {});
}

void RepositoryPage::downloadBigFilesAhead()
{
    core::AheadSituation situation;
    situation.enabled = m_settings.downloadAhead();
    situation.onMetered = m_settings.downloadAheadOnMetered();
    situation.metered = connectionIsMetered();
    situation.syncing = !m_syncing.isNull();
    situation.running = m_backend.isDownloadingAhead();
    situation.newOnline = m_state.status().behindCount;
    if (!core::BigFilesAhead::shouldStart(situation))
        return;

    QPointer<core::GitOperation> operation;
    operation = m_backend.downloadBigFilesAhead(m_settings.downloadAheadMaxFileBytes(),
                                                [this](const core::AheadPlan &plan, const QStringList &people) {
        QString words = people.size() == 1
            ? core::L(QStringLiteral("project.aheadFromOne"), {{QStringLiteral("name"), people.first()}})
            : core::L(QStringLiteral("project.aheadFromTeam"));
        words += QLatin1Char('\n') + core::Ln(QStringLiteral("project.aheadFiles"), int(plan.files.size()),
                                               {{QStringLiteral("size"), QLocale().formattedDataSize(plan.bytes, 1,
                                                                                QLocale::DataSizeTraditionalFormat)}});
        if (!plan.tooBig.isEmpty())
            words += QLatin1Char('\n') + core::Ln(QStringLiteral("project.aheadTooBig"), int(plan.tooBig.size()));
        m_aheadWords = words;
        if (!m_syncing) {
            m_syncProgress->setToolTip(words);
            m_syncProgress->setProgress(-1.0);
            m_syncProgress->show();
        }
        updateSyncButton();
    });
    connect(operation, &core::GitOperation::progress, this, [this](int percent) {
        if (!m_syncing && !m_aheadWords.isEmpty())
            m_syncProgress->setProgress(percent >= 0 ? percent / 100.0 : -1.0);
    });
    // Quiet either way: a download that stopped or failed is left for Sync to do.
    const auto ended = [this] {
        if (m_aheadWords.isEmpty())
            return;
        m_aheadWords.clear();
        if (!m_syncing) {
            m_syncProgress->stop();
            m_syncProgress->hide();
        }
        m_syncProgress->setToolTip(QString());
        updateSyncButton();
    };
    onFinished(this, operation, ended, [ended](const core::UserFacingError &) { ended(); });
}

void RepositoryPage::showUndo(const QString &message, std::function<void()> undo)
{
    const quint64 id = ++m_undoCounter;
    m_undoSteps.append({id, message, std::move(undo), QDateTime::currentDateTime()});
    while (m_undoSteps.size() > kUndoSteps)
        m_undoSteps.removeFirst();

    m_undoNotice->setText(message);
    m_undoNotice->clearButtons();
    QPushButton *button = m_undoNotice->addButton(core::L(QStringLiteral("project.undo")));
    button->setIcon(themeIcon(QStringLiteral("undo")));
    button->setToolTip(Shortcuts::tip(core::L(QStringLiteral("project.undo")), QStringLiteral("undo")));
    m_undoButton = button;
    connect(button, &QPushButton::clicked, this, [this, id] { runUndo(id); });
    if (m_undoSteps.size() > 1) {
        QPushButton *earlier = m_undoNotice->addButton(core::L(QStringLiteral("project.undoEarlier")));
        earlier->setToolTip(core::L(QStringLiteral("project.undoEarlierHint")));
        connect(earlier, &QPushButton::clicked, this, [this, earlier] {
            QMenu menu(this);
            fillUndoMenu(menu, true);
            menu.exec(earlier->mapToGlobal(QPoint(0, earlier->height())));
        });
    }
    QPushButton *dismiss = m_undoNotice->addButton(core::L(QStringLiteral("project.ok")));
    connect(dismiss, &QPushButton::clicked, m_undoNotice, &QWidget::hide);
    m_undoNotice->show();
}

void RepositoryPage::runUndo(quint64 id)
{
    const auto step = std::find_if(m_undoSteps.cbegin(), m_undoSteps.cend(), [id](const UndoStep &candidate) { return candidate.id == id; });
    if (step == m_undoSteps.cend())
        return;
    const std::function<void()> undo = step->undo;
    m_undoSteps.erase(step);
    m_undoNotice->hide();
    // Undo is itself an operation, and it must not be the one that hides its own bar first.
    m_undoRunning = true;
    undo();
    m_undoRunning = false;
}

void RepositoryPage::fillUndoMenu(QMenu &menu, bool skipNewest)
{
    const QLocale locale;
    for (qsizetype i = m_undoSteps.size() - (skipNewest ? 2 : 1); i >= 0; --i) {
        const UndoStep &step = m_undoSteps.at(i);
        const quint64 id = step.id;
        menu.addAction(core::L(QStringLiteral("project.undoStep"),
                               {{QStringLiteral("what"), step.message},
                                {QStringLiteral("when"), locale.toString(step.when.time(), QLocale::ShortFormat)}}),
                       this, [this, id] { runUndo(id); });
    }
    if (menu.isEmpty())
        menu.addAction(core::L(QStringLiteral("project.undoNothing")))->setEnabled(false);
}

void RepositoryPage::followFileRef(const QString &path, const QString &snapshotId)
{
    if (!snapshotId.isEmpty()) {
        m_timeline->selectSnapshot(snapshotId);
        m_tabBar->setCurrentIndex(HistoryTab);
        m_history->showSnapshotFile(snapshotId, path);
        return;
    }
    m_tabBar->setCurrentIndex(FilesTab);
    m_files->reveal(path);
}

void RepositoryPage::fillActionsMenu(QMenu &menu)
{
    for (const core::Action &action : m_actionsView->actions()) {
        QAction *item = menu.addAction(themeIcon(QStringLiteral("action")), action.name);
        item->setToolTip(action.description);
        const QString id = action.id;
        connect(item, &QAction::triggered, this, [this, id] {
            m_tabBar->setCurrentIndex(ActionsTab); // its output shows there
            m_actionsView->run(id);
        });
    }
    if (!m_actionsView->actions().isEmpty())
        menu.addSeparator();
    connect(menu.addAction(themeIcon(QStringLiteral("add")), core::L(QStringLiteral("menu.newActionMore"))), &QAction::triggered, this, [this] {
        m_tabBar->setCurrentIndex(ActionsTab);
        m_actionsView->newAction();
    });
}

void RepositoryPage::setConsoleAvailable(bool available)
{
    m_consoleAvailable = available;
    m_tabBar->setCardVisible(ConsoleTab, available);
    m_tabBar->setCardVisible(ActionsTab, available); // actions run raw git commands: Advanced mode only
    if (!available && (m_tabBar->currentIndex() == ConsoleTab || m_tabBar->currentIndex() == ActionsTab))
        m_tabBar->setCurrentIndex(ChangesTab);
    updateRailFold();
}

void RepositoryPage::addShortcuts()
{
    const auto section = [this](const QString &id, int tab) {
        Shortcuts::add(this, id, Qt::WindowShortcut, [this, tab] {
            if (tab != ConsoleTab || m_consoleAvailable)
                m_tabBar->setCurrentIndex(tab);
        });
    };
    section(QStringLiteral("sectionChanges"), ChangesTab);
    section(QStringLiteral("sectionAllVersions"), AllVersionsTab);
    section(QStringLiteral("sectionFileTree"), FilesTab);
    section(QStringLiteral("sectionActivity"), ActivityTab);
    section(QStringLiteral("sectionReserved"), ReservedTab);
    section(QStringLiteral("sectionHelp"), HelpTab);
    section(QStringLiteral("sectionConsole"), ConsoleTab);
    section(QStringLiteral("sectionNotes"), NotesTab);
    Shortcuts::add(this, QStringLiteral("search"), Qt::WindowShortcut, [this] {
        if (m_tabBar->currentIndex() == ChangesTab && m_changes->focusSearch())
            return;
        m_railSearch->setFocus(Qt::ShortcutFocusReason);
        m_railSearch->selectAll();
    });
    Shortcuts::add(this, QStringLiteral("sync"), Qt::WindowShortcut, [this] {
        if (m_sync->isEnabled())
            onSyncClicked();
    });
    Shortcuts::add(this, QStringLiteral("checkOnline"), Qt::WindowShortcut, [this] { checkOnline(); });
    Shortcuts::add(this, QStringLiteral("toggleRail"), Qt::WindowShortcut, [] {
        RegionLayouts::instance().setRailHidden(!RegionLayouts::instance().railHidden());
    });
    Shortcuts::add(this, QStringLiteral("toggleViewer"), Qt::WindowShortcut, [] {
        RegionLayouts::instance().setViewerPinned(!RegionLayouts::instance().viewerPinned());
    });
    Shortcuts::add(this, QStringLiteral("pickVersion"), Qt::WindowShortcut, [this] { m_versionPicker->openPopup(); });
    Shortcuts::add(this, QStringLiteral("newVersion"), Qt::WindowShortcut, [this] { startNewVersion(); });
    Shortcuts::add(this, QStringLiteral("undo"), Qt::WindowShortcut, [this] {
        if (m_undoNotice->isVisible() && m_undoButton)
            m_undoButton->click();
    });
    Shortcuts::add(this, QStringLiteral("shortcuts"), Qt::WindowShortcut, [this] { ShortcutsDialog(this).exec(); });
    Shortcuts::add(this, QStringLiteral("nextRegion"), Qt::WindowShortcut, [this] { focusRegion(1); });
    Shortcuts::add(this, QStringLiteral("previousRegion"), Qt::WindowShortcut, [this] { focusRegion(-1); });
}

void RepositoryPage::focusRegion(int step)
{
    QWidget *screen = m_screens->currentWidget();
    DiffView *inspector = nullptr;
    if (screen) {
        for (DiffView *candidate : screen->findChildren<DiffView *>()) {
            if (candidate->isVisible()) {
                inspector = candidate;
                break;
            }
        }
    }
    QList<QWidget *> regions;
    if (m_rail->isVisible())
        regions << m_rail;
    if (screen)
        regions << screen;
    if (inspector)
        regions << inspector;
    // The region the keyboard is in now; the Inspector counts before the screen that holds it.
    QWidget *focus = QApplication::focusWidget();
    int current = -1;
    for (qsizetype i = regions.size() - 1; i >= 0 && current < 0; --i) {
        if (focus && (focus == regions[i] || regions[i]->isAncestorOf(focus)))
            current = int(i);
    }
    if (regions.isEmpty())
        return;
    const int count = int(regions.size());
    const int next = current < 0 ? 0 : (current + step + count) % count;
    QWidget *region = regions[next];
    // The first control in the region that takes the keyboard, outside the Inspector for the screen.
    for (QWidget *candidate = region->nextInFocusChain(); candidate && candidate != region; candidate = candidate->nextInFocusChain()) {
        if (!region->isAncestorOf(candidate) || (region == screen && inspector && inspector->isAncestorOf(candidate)))
            continue;
        if (candidate->isVisible() && candidate->isEnabled() && (candidate->focusPolicy() & Qt::TabFocus)) {
            candidate->setFocus(Qt::TabFocusReason);
            return;
        }
    }
    region->setFocus(Qt::TabFocusReason);
}

void RepositoryPage::updateReservedBadge()
{
    m_tabBar->setDot(ReservedTab, m_state.locks().isEmpty() ? QString() : core::L(QStringLiteral("rail.dot.reserved")));
    updateRailFold();
}

void RepositoryPage::updateRailFold()
{
    if (!m_railFold)
        return;
    // The same icons, in the same order, as the cards inside (addTab above).
    QList<std::pair<int, QString>> sections{{PutAsideTab, QStringLiteral("put-aside")}, {HelpTab, QStringLiteral("help")},
                                            {NotesTab, QStringLiteral("edit-file")}, {ReservedTab, QStringLiteral("lock")}};
    if (m_consoleAvailable) {
        sections.emplaceBack(ConsoleTab, QStringLiteral("console"));
        sections.emplaceBack(ActionsTab, QStringLiteral("action"));
    }
    QStringList icons;
    QString current;
    for (const auto &[tab, icon] : std::as_const(sections)) {
        icons.append(icon);
        if (tab == m_tabBar->currentIndex())
            current = icon;
    }
    RailFoldHeader *header = m_railFold->header();
    header->setIcons(icons);
    header->setCurrentIcon(current);
    // Folded, the header carries the cards' dots, so kept work is never out of sight.
    QStringList dots;
    if (!m_state.putAside().isEmpty())
        dots.append(core::L(QStringLiteral("rail.dot.putAside")));
    if (!m_state.locks().isEmpty())
        dots.append(core::L(QStringLiteral("rail.dot.reserved")));
    header->setDot(dots.join(QLatin1Char('\n')));
}

} // namespace gitease::ui
