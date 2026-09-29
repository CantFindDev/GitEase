#include "ui/pages/RepositoryPage.h"
#include "core/i18n/Localization.h"
#include "app/settings/AppSettings.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/lfs/BigFiles.h"
#include "core/model/SyncAdvice.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BigFileOfferDialog.h"
#include "ui/dialogs/BringInDialog.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/LargeFilesDialog.h"
#include "ui/dialogs/PublishDialog.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/GitHubSession.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/views/ChangesView.h"
#include "ui/views/NotesView.h"
#include "ui/views/ProjectFilesView.h"
#include "ui/views/PutAsideView.h"
#include "ui/views/HelpView.h"
#include "ui/views/TimelineView.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/shell/RailNav.h"
#include "ui/shell/RailTimeline.h"
#include "ui/shell/VersionPicker.h"
#include "ui/widgets/NoticeBar.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QChildEvent>
#include <QDockWidget>
#include <QMainWindow>
#include <QFileInfo>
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
#include <QToolTip>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {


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

} // namespace

RepositoryPage::RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, GitHubSession &session,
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
    , m_decisionNotice(new NoticeBar(NoticeBar::Tone::Warning, this))
    , m_undoNotice(new NoticeBar(NoticeBar::Tone::Neutral, this))
    , m_tabBar(new RailNav(this))
    , m_timeline(new RailTimeline(backend, this))
    , m_viewToggle(new SegmentedToggle(this))
    , m_panelArea(new QMainWindow(this))
    , m_changes(new ChangesView(backend, platform, settings,
                                [this](const QString &message, std::function<void()> undo) { showUndo(message, std::move(undo)); },
                                m_panelArea))
    , m_history(new TimelineView(backend, platform, TimelineView::Mode::CurrentVersion, settings, m_panelArea))
    , m_allVersions(new TimelineView(backend, platform, TimelineView::Mode::AllVersions, settings, m_panelArea))
    , m_putAside(new PutAsideView(backend, settings, m_panelArea))
    , m_help(new HelpView(backend, m_panelArea))
    , m_files(new ProjectFilesView(backend, settings, m_panelArea))
    , m_notes(new NotesView(backend, m_panelArea))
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
    connect(m_bringInMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildBringInMenu);
    m_moreMenu->setToolTipsVisible(true);
    connect(m_moreMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildMoreMenu);

    m_versionHint->setWordWrap(true);
    m_versionHint->setFont(themeFont(QStringLiteral("sm")));
    m_versionHint->setForegroundRole(QPalette::PlaceholderText);

    m_sync->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_sync, &QPushButton::clicked, this, &RepositoryPage::onSyncClicked);
    auto *checkNow = new IconButton(QStringLiteral("refresh"), core::L(QStringLiteral("rail.checkNow")), this, false);
    connect(checkNow, &QToolButton::clicked, this, &RepositoryPage::checkOnline);

    auto *syncRow = new QHBoxLayout;
    syncRow->setSpacing(themeSpace(QStringLiteral("xs")));
    syncRow->addWidget(m_sync, 1);
    syncRow->addWidget(checkNow);

    // ---- Notices ----
    // Each bar says what it is with a picture as well as with its colour (docs/07).
    m_visitNotice->setIconName(QStringLiteral("history"));
    m_decisionNotice->setIconName(QStringLiteral("conflict"));
    m_undoNotice->setIconName(QStringLiteral("undo"));
    m_visitNotice->setText(core::L(QStringLiteral("project.wentBackOldSnapshotFilesLook")));
    connect(m_visitNotice->addButton(core::L(QStringLiteral("project.returnLatest"))), &QPushButton::clicked, this,
            [this] { whenSucceeded(this, m_backend.returnToLatest(), [] {}); });
    connect(m_visitNotice->addButton(core::L(QStringLiteral("project.keepWorkingHereMore"))), &QPushButton::clicked, this, &RepositoryPage::startNewVersion);
    m_visitNotice->hide();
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
    // Each panel is a dock widget, so it can be dragged somewhere else, floated or hidden. In the
    // Simple layout they are stacked on top of each other and the big tabs choose between them,
    // which is how GitEase looked before docking existed (docs/07).
    // A QMainWindow is a window by default; inside another screen it has to be told it is an
    // ordinary widget, or it never appears at all.
    m_panelArea->setWindowFlags(Qt::Widget);
    m_panelArea->installEventFilter(this);
    m_panelArea->setDockNestingEnabled(true);
    // Dock animations are movement like any other, so they follow the Reduce animations setting.
    QMainWindow::DockOptions options = QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks;
    if (Motion::enabled())
        options |= QMainWindow::AnimatedDocks;
    m_panelArea->setDockOptions(options);
    // Everything here is a panel, so there is no middle: with no central widget the dock areas
    // divide the whole area between them, and nothing is left over as a grey band.
    m_panelArea->setCentralWidget(nullptr);
    m_panelArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_panelArea->setMinimumHeight(240);

    const auto addPanel = [this](QWidget *panel, const QString &title, const QString &objectName) {
        auto *dock = new QDockWidget(title, m_panelArea);
        dock->setObjectName(objectName); // saveState needs a name it can write down
        dock->setWidget(panel);
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable
                          | QDockWidget::DockWidgetClosable);
        // A panel squeezed below this is unreadable; the area grows a scroll bar instead.
        panel->setMinimumSize(320, 200);
        m_panelArea->addDockWidget(Qt::LeftDockWidgetArea, dock);
        m_docks.append(dock);
    };
    addPanel(m_changes, core::L(QStringLiteral("project.changedFiles")), QStringLiteral("panel.changes"));
    addPanel(m_history, core::L(QStringLiteral("project.history")), QStringLiteral("panel.history"));
    addPanel(m_allVersions, core::L(QStringLiteral("project.allVersions")), QStringLiteral("panel.versions"));
    addPanel(m_putAside, core::L(QStringLiteral("project.putAside")), QStringLiteral("panel.putAside"));
    addPanel(m_help, core::L(QStringLiteral("project.help")), QStringLiteral("panel.help"));
    addPanel(m_files, core::L(QStringLiteral("project.fileTree")), QStringLiteral("panel.files"));
    addPanel(m_notes, core::L(QStringLiteral("project.notes")), QStringLiteral("panel.notes"));
    connect(m_tabBar, &RailNav::currentChanged, this, &RepositoryPage::showTab);
    // The rail's list and switch are the other ways to reach the first three sections.
    m_tabBar->setCardVisible(ChangesTab, false);
    m_tabBar->setCardVisible(HistoryTab, false);
    m_tabBar->setCardVisible(AllVersionsTab, false);
    m_tabBar->setCardVisible(FilesTab, false);
    m_tabBar->setCardVisible(NotesTab, false);
    m_tabBar->setCompact(true);
    m_history->setListVisible(false); // the rail is the list; the History panel shows the chosen snapshot
    m_viewToggle->addOption(QStringLiteral("history"), core::L(QStringLiteral("rail.sections.timeline")));
    m_viewToggle->addOption(QStringLiteral("versions"), core::L(QStringLiteral("rail.sections.allVersions")));
    m_viewToggle->addOption(QStringLiteral("folder"), core::L(QStringLiteral("rail.sections.fileTree")));
    m_viewToggle->setAccessibleName(core::L(QStringLiteral("rail.sections.switcherName")));
    connect(m_viewToggle, &SegmentedToggle::currentIndexChanged, this, [this](int index) {
        if (index == 1) {
            m_tabBar->setCurrentIndex(AllVersionsTab);
        } else if (index == 2) {
            m_tabBar->setCurrentIndex(FilesTab);
        } else if (m_tabBar->currentIndex() == AllVersionsTab || m_tabBar->currentIndex() == FilesTab) {
            m_tabBar->setCurrentIndex(ChangesTab);
            m_timeline->selectChangedFiles();
        }
    });
    auto *railSearch = new SearchField(core::L(QStringLiteral("rail.search.placeholder")), this);
    connect(railSearch, &SearchField::searchChanged, m_timeline, &RailTimeline::setFilter);
    connect(m_timeline, &RailTimeline::matchCountChanged, railSearch, [railSearch](int count) {
        railSearch->setMatchCount(railSearch->text().isEmpty() ? -1 : count);
    });
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, railSearch, [railSearch] {
        railSearch->setFocus(Qt::ShortcutFocusReason);
        railSearch->selectAll();
    });
    connect(m_timeline, &RailTimeline::rowMenuRequested, this, [this](const QPoint &where) {
        // The rail chose the row a moment ago; the History panel now has it and owns its actions.
        m_history->showMenuForSelection(where);
    });
    auto *legend = new IconButton(QStringLiteral("info"), core::L(QStringLiteral("rail.legend.title")), this, false);
    connect(legend, &QToolButton::clicked, this, [legend] {
        QToolTip::showText(legend->mapToGlobal(QPoint(0, 0)),
                           QStringLiteral("<b>%1</b><br>%2").arg(core::L(QStringLiteral("rail.legend.title")).toHtmlEscaped(),
                                                                 core::L(QStringLiteral("rail.legend.body")).toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"))),
                           legend);
    });
    connect(m_changes, &ChangesView::syncRequested, this, &RepositoryPage::onSyncClicked);
    connect(m_timeline, &RailTimeline::changedFilesChosen, this, [this] { m_tabBar->setCurrentIndex(ChangesTab); });
    connect(m_timeline, &RailTimeline::snapshotChosen, this, [this](const core::Snapshot &snapshot) {
        m_history->showSnapshotById(snapshot.id);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    connect(m_timeline, &RailTimeline::incomingChosen, this, [this](const core::Snapshot &snapshot) {
        m_history->showIncoming(snapshot);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    connect(m_timeline, &RailTimeline::noteChosen, this, [this](const QString &snapshotId, int noteIndex) {
        m_notes->setGroups(m_timeline->noteGroups(), [this](const QString &userId) { return m_timeline->emailForUserId(userId); });
        m_notes->showNote(snapshotId, noteIndex);
        m_tabBar->setCurrentIndex(NotesTab);
    });
    connect(m_timeline, &RailTimeline::notesChanged, this, [this] {
        m_notes->setGroups(m_timeline->noteGroups(), [this](const QString &userId) { return m_timeline->emailForUserId(userId); });
    });
    connect(m_notes, &NotesView::snapshotRequested, this, [this](const core::Snapshot &snapshot) {
        m_timeline->selectSnapshot(snapshot.id);
        m_history->showSnapshotById(snapshot.id);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    connect(m_timeline, &RailTimeline::keptChosen, this, [this](const core::PutAsideEntry &entry) {
        m_history->showKeptByRef(entry.ref);
        m_tabBar->setCurrentIndex(HistoryTab);
    });
    auto *showPutAside = new QCheckBox(core::L(QStringLiteral("rail.showPutAside")), this);
    showPutAside->setToolTip(core::L(QStringLiteral("rail.showPutAsideHint")));
    showPutAside->setFont(themeFont(QStringLiteral("sm")));
    showPutAside->setChecked(settings.railShowsPutAside());
    m_timeline->setShowPutAside(showPutAside->isChecked());
    connect(showPutAside, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.setRailShowsPutAside(on);
        m_timeline->setShowPutAside(on);
    });
    const QList<QKeySequence> tabKeys{QKeySequence(Qt::CTRL | Qt::Key_1), QKeySequence(Qt::CTRL | Qt::Key_2),
                                      QKeySequence(Qt::CTRL | Qt::Key_3), QKeySequence(Qt::CTRL | Qt::Key_4),
                                      QKeySequence(Qt::CTRL | Qt::Key_5)};
    for (int i = 0; i < tabKeys.size(); ++i)
        connect(new QShortcut(tabKeys[i], this), &QShortcut::activated, this, [this, i] { m_tabBar->setCurrentIndex(i); });

    // The rail on the left, the workspace on the right, separated by space rather than a line.
    const int gutter = themeSpace(QStringLiteral("lg"));
    auto *rail = new QWidget(this);
    rail->setAccessibleName(core::L(QStringLiteral("rail.name")));
    auto *railLayout = new QVBoxLayout(rail);
    railLayout->setContentsMargins(gutter, gutter, themeSpace(QStringLiteral("sm")), gutter);
    railLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    railLayout->addWidget(m_versionPicker);
    railLayout->addLayout(syncRow);
    railLayout->addWidget(m_versionHint);
    railLayout->addSpacing(themeSpace(QStringLiteral("sm")));
    railLayout->addWidget(m_viewToggle);
    railLayout->addWidget(railSearch);
    railLayout->addWidget(m_timeline, 1);
    railLayout->addWidget(m_tabBar);
    auto *footer = new QHBoxLayout;
    footer->setSpacing(themeSpace(QStringLiteral("xs")));
    footer->addWidget(showPutAside, 1);
    footer->addWidget(legend);
    footer->addWidget(showFolder);
    railLayout->addLayout(footer);
    rail->setMinimumWidth(Theme::instance().size(QStringLiteral("pane.railMin"), 260));
    rail->setMaximumWidth(Theme::instance().size(QStringLiteral("pane.railMax"), 420));

    auto *workspace = new QWidget(this);
    auto *workspaceLayout = new QVBoxLayout(workspace);
    workspaceLayout->setContentsMargins(themeSpace(QStringLiteral("sm")), gutter, gutter, themeSpace(QStringLiteral("sm")));
    workspaceLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    workspaceLayout->addWidget(m_visitNotice);
    workspaceLayout->addWidget(m_decisionNotice);
    workspaceLayout->addWidget(m_undoNotice);
    workspaceLayout->addWidget(m_panelArea, 1);
    workspace->setMinimumWidth(Theme::instance().size(QStringLiteral("pane.workspaceMin"), 380));

    auto *studio = new QSplitter(Qt::Horizontal, this);
    studio->addWidget(rail);
    studio->addWidget(workspace);
    studio->setChildrenCollapsible(false);
    studio->setStretchFactor(0, 0);
    studio->setStretchFactor(1, 1);
    studio->handle(1)->setAccessibleName(core::L(QStringLiteral("rail.resize")));
    const QByteArray split = settings.studioSplitter();
    if (split.isEmpty() || !studio->restoreState(split))
        studio->setSizes({Theme::instance().size(QStringLiteral("pane.railDefault"), 300), 10000});
    connect(studio, &QSplitter::splitterMoved, this, [this, studio] { m_settings.setStudioSplitter(studio->saveState()); });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(studio, 1);

    // The Undo bar stays up until the person does the next thing, rather than counting to twenty and
    // vanishing while they are still reading it. Their next action is what makes it stale.
    connect(backend.queue(), &core::OperationQueue::operationStarted, this, [this] {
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
    restoreLayout();
    onOpened();
}

void RepositoryPage::setAdvancedMode(bool advanced)
{
    m_help->setAdvancedMode(advanced);
    m_history->setAdvancedMode(advanced);
    m_allVersions->setAdvancedMode(advanced);
    m_putAside->setAdvancedMode(advanced);
}

void RepositoryPage::onOpened()
{
    m_undoNotice->hide();
    m_wasDeciding = false;
    m_versions.clear();
    m_versionsLoadedFor.clear();
    m_tabBar->setCurrentIndex(ChangesTab);
    showTab(ChangesTab);
    m_lastCheckProblem.clear();
    onStatusChanged();
    if (m_state.isOpen())
        QTimer::singleShot(1500, this, &RepositoryPage::checkOnline);
}

void RepositoryPage::onStatusChanged()
{
    const core::RepoStatus &status = m_state.status();
    const QString key = QStringLiteral("%1|%2|%3").arg(status.versionName, status.headCommit).arg(status.detached);
    if (m_state.isOpen() && m_state.hasStatus() && key != m_versionsLoadedFor) {
        m_versionsLoadedFor = key;
        loadVersionList();
    }
    rebuildVersionPicker();
    updateTabs();
    updateNotices();
    updateSyncButton();
}

void RepositoryPage::showTab(int index)
{
    // The rail follows whichever way the section was chosen: the switch says whether the graph is
    // up, and the list keeps its choice only while it is what is on screen.
    {
        const QSignalBlocker blocker(m_viewToggle);
        m_viewToggle->setCurrentIndex(index == AllVersionsTab ? 1 : index == FilesTab ? 2 : 0);
    }
    // Changing section dissolves from the old screen to the new one rather than cutting.
    if (m_layout == Layout::Simple && index >= 0 && index < m_docks.size() && !m_docks.at(index)->isVisible())
        Motion::crossFade(m_panelArea);
    if (index == ChangesTab)
        m_timeline->selectChangedFiles();
    else if (index != HistoryTab && index != NotesTab)
        m_timeline->clearChoice();
    // Whatever the layout, choosing a tab means "show me that panel": it is raised if it shares a
    // place with others, and comes back if it was closed.
    if (m_layout == Layout::Simple) {
        // Exactly one panel, so the big tabs are the only place a panel is named.
        for (int i = 0; i < m_docks.size(); ++i)
            m_docks.at(i)->setVisible(i == index);
    } else if (index >= 0 && index < m_docks.size()) {
        QDockWidget *dock = m_docks.at(index);
        dock->show();
        dock->raise();
    }
    // The two timelines load only while they are being looked at. In the Simple layout that means
    // the chosen tab; in the others, any panel that is on screen.
    const auto beingLooked = [this, index](int tab) {
        QDockWidget *dock = m_docks.value(tab);
        if (!dock || !dock->isVisible())
            return false;
        return m_layout != Layout::Simple || index == tab;
    };
    m_history->setActive(beingLooked(HistoryTab));
    m_allVersions->setActive(beingLooked(AllVersionsTab));
    m_files->setActive(beingLooked(FilesTab));
}

void RepositoryPage::applyLayout(Layout layout)
{
    m_layout = layout;
    QDockWidget *changes = m_docks.value(ChangesTab);
    QDockWidget *history = m_docks.value(HistoryTab);
    QDockWidget *versions = m_docks.value(AllVersionsTab);
    QDockWidget *putAside = m_docks.value(PutAsideTab);
    QDockWidget *help = m_docks.value(HelpTab);
    QDockWidget *files = m_docks.value(FilesTab);
    QDockWidget *notes = m_docks.value(NotesTab);
    if (!changes || !history || !versions || !putAside || !help || !files || !notes)
        return;

    for (QDockWidget *dock : std::as_const(m_docks)) {
        dock->setFloating(false);
        dock->show();
        m_panelArea->addDockWidget(Qt::LeftDockWidgetArea, dock);
    }

    switch (layout) {
    case Layout::Simple:
        // One panel at a time, chosen with the big tabs, which is what GitEase has always been.
        // The panels are not stacked into a tab strip, because the big tabs already are one: only
        // the chosen panel is on screen, and showTab() decides which (see below).
        break;

    case Layout::Review:
        // What you changed on the left, what has happened on the right.
        m_panelArea->addDockWidget(Qt::RightDockWidgetArea, history);
        m_panelArea->tabifyDockWidget(history, versions);
        m_panelArea->tabifyDockWidget(history, putAside);
        m_panelArea->tabifyDockWidget(history, files);
        m_panelArea->tabifyDockWidget(history, notes);
        history->raise(); // the timeline is what this arrangement is for
        help->hide();
        break;

    case Layout::Advanced:
        // Everything at once: the changes, the timeline, and the graph and console underneath.
        m_panelArea->addDockWidget(Qt::RightDockWidgetArea, history);
        m_panelArea->addDockWidget(Qt::BottomDockWidgetArea, versions);
        m_panelArea->tabifyDockWidget(versions, putAside);
        m_panelArea->tabifyDockWidget(versions, help);
        m_panelArea->tabifyDockWidget(versions, files);
        m_panelArea->tabifyDockWidget(versions, notes);
        versions->raise();
        break;
    }

    setDockTitlesVisible(layout != Layout::Simple);
    changes->raise();
    makeRoomForPanels();
    shareOutPanelRoom();
    // The window may only have grown once Qt has been round the event loop, and the panels share
    // out what there is then.
    QTimer::singleShot(0, this, &RepositoryPage::shareOutPanelRoom);
    showTab(m_tabBar->currentIndex());
}

void RepositoryPage::shareOutPanelRoom()
{
    // Qt builds the strip that tabified docks share only when it needs one, so it can appear after
    // the layout was applied.
    setDockTitlesVisible(m_layout != Layout::Simple);

    QDockWidget *changes = m_docks.value(ChangesTab);
    QDockWidget *history = m_docks.value(HistoryTab);
    QDockWidget *versions = m_docks.value(AllVersionsTab);
    if (!changes || !history || !versions || m_layout == Layout::Simple)
        return;
    // What you are working on gets a little less room than what you are looking at, and the two
    // rows of the busiest arrangement share the height evenly.
    m_panelArea->resizeDocks({changes, history}, {2, 3}, Qt::Horizontal);
    if (m_layout == Layout::Advanced) {
        const int half = std::max(m_panelArea->height() / 2, 1);
        m_panelArea->resizeDocks({changes, history, versions}, {half, half, half}, Qt::Vertical);
    }
}

void RepositoryPage::makeRoomForPanels()
{
    // Several panels at once need more window than one does. Rather than letting them squeeze into
    // each other, the window grows to fit -- never past the screen, and never smaller than the
    // person already made it.
    QWidget *top = window();
    if (!top || top->isMaximized() || top->isFullScreen())
        return;

    if (m_layout == Layout::Simple)
        return; // one panel at a time fits in whatever window there is

    // What a panel needs to be readable: its own idea of a minimum, with a floor under it and a
    // ceiling over it, because a panel that asks for half a screen would bully the rest.
    const auto roomFor = [](QWidget *panel) {
        const QSize asked = panel->minimumSizeHint();
        return QSize(std::clamp(asked.width(), 380, 620), std::clamp(asked.height(), 220, 380));
    };
    const QSize changesRoom = roomFor(m_changes);
    const QSize historyRoom = roomFor(m_history);
    const QSize versionsRoom = roomFor(m_allVersions);

    const int gutters = 3 * themeSpace(QStringLiteral("md"));
    const int chromeHeight = top->height() - m_panelArea->height();
    QSize wanted = top->size();
    wanted.setWidth(std::max(wanted.width(), changesRoom.width() + historyRoom.width() + gutters));
    int panelsHeight = std::max(changesRoom.height(), historyRoom.height());
    if (m_layout == Layout::Advanced)
        panelsHeight += versionsRoom.height();
    wanted.setHeight(std::max(wanted.height(), chromeHeight + panelsHeight));
    if (const QScreen *screen = top->screen())
        wanted = wanted.boundedTo(screen->availableGeometry().size());
    if (wanted != top->size())
        top->resize(wanted);
}

bool RepositoryPage::eventFilter(QObject *watched, QEvent *event)
{
    // Qt builds the strip that tabified panels share when it first needs one, which can be long
    // after the layout was applied.
    if (watched == m_panelArea && event->type() == QEvent::ChildAdded) {
        if (qobject_cast<QTabBar *>(static_cast<QChildEvent *>(event)->child()))
            QTimer::singleShot(0, this, [this] { setDockTitlesVisible(m_layout != Layout::Simple); });
    }
    return QWidget::eventFilter(watched, event);
}

void RepositoryPage::setDockTitlesVisible(bool visible)
{
    // In the Simple layout the big tabs already say which panel is which. A title bar on each one,
    // and a tab strip under them naming them again, would be the same label three times.
    for (QTabBar *strip : m_panelArea->findChildren<QTabBar *>())
        strip->setVisible(visible);
    for (QDockWidget *dock : std::as_const(m_docks)) {
        if (visible) {
            if (QWidget *empty = dock->titleBarWidget()) {
                dock->setTitleBarWidget(nullptr);
                empty->deleteLater();
            }
        } else if (!dock->titleBarWidget()) {
            dock->setTitleBarWidget(new QWidget(dock));
        }
    }
}

void RepositoryPage::resetLayout()
{
    applyLayout(m_layout);
    saveLayout();
}

void RepositoryPage::saveLayout() const
{
    m_settings.setPanelLayout(int(m_layout), m_panelArea->saveState());
}

void RepositoryPage::restoreLayout()
{
    applyLayout(Layout(std::clamp(m_settings.panelLayoutPreset(), 0, 2)));
    const QByteArray state = m_settings.panelLayoutState();
    if (!state.isEmpty())
        m_panelArea->restoreState(state);
    setDockTitlesVisible(m_layout != Layout::Simple);
}

void RepositoryPage::updateTabs()
{
    const core::RepoStatus &status = m_state.status();
    const qsizetype changed = status.files.size();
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
    const qsizetype kept = m_state.putAside().size();
    m_tabBar->setBadge(PutAsideTab, kept > 0 ? QString::number(kept) : QString());
}

void RepositoryPage::updateNotices()
{
    const core::RepoStatus &status = m_state.status();
    m_visitNotice->setVisible(status.isVisiting());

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
    if (!status.hasFirstSnapshot())
        blocker = core::L(QStringLiteral("project.saveFirstSnapshotChangedFilesAfter"));
    else if (status.needsDecisions())
        blocker = core::L(QStringLiteral("project.finishDecidingAboutFilesBelowFirst"));
    else if (status.isVisiting())
        blocker = core::L(QStringLiteral("project.wentBackTimePickVersionList"));
    const QString general = m_versions.size() <= 1
        ? core::L(QStringLiteral("project.wantTryIdeaWithoutChangingVersion"), {{QStringLiteral("version"), status.versionName}})
        : core::L(QStringLiteral("project.switchPickAnotherVersionListUnsaved"), {{QStringLiteral("version"), status.versionName}});
    m_versionHint->setText(blocker);
    m_versionHint->setVisible(!blocker.isEmpty());
    m_versionPicker->setToolTip(general);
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
        if (version.isCurrent)
            continue;
        QAction *action = m_bringInMenu->addAction(colorDot(TimelineDelegate::laneColor(colors.value(version.name))),
                                                   core::L(QStringLiteral("project.versionIntoVersionMore"), {{QStringLiteral("version"), version.name}, {QStringLiteral("version2"), current}}));
        connect(action, &QAction::triggered, this, [this, name = version.name] { bringIn(name); });
    }
    if (m_bringInMenu->isEmpty())
        m_bringInMenu->addAction(core::L(QStringLiteral("project.noOtherVersionsYet")))->setEnabled(false);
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

    QAction *bigFiles = m_moreMenu->addAction(core::L(QStringLiteral("project.bigFilesPhotosVideoDMore")));
    bigFiles->setToolTip(core::L(QStringLiteral("project.keepHugeFilesOutHistoryProject")));
    connect(bigFiles, &QAction::triggered, this, [this] {
        LargeFilesDialog dialog(m_backend, this);
        if (dialog.exec() == QDialog::Accepted)
            m_backend.refreshLocks();
    });

    m_moreMenu->addSeparator();
    QMenu *remove = m_moreMenu->addMenu(core::L(QStringLiteral("project.deleteVersion")));
    remove->setToolTipsVisible(true);
    for (const core::VersionInfo &version : std::as_const(m_versions)) {
        if (version.isCurrent)
            continue;
        QAction *del = remove->addAction(version.name);
        del->setEnabled(version.isMergedIntoCurrent);
        del->setToolTip(version.isMergedIntoCurrent
                            ? core::L(QStringLiteral("project.everythingAlreadyPartVersionNothingLost"), {{QStringLiteral("version"), current}})
                            : core::L(QStringLiteral("project.hasSnapshotsArentVersionYetBring"), {{QStringLiteral("version"), current}}));
        connect(del, &QAction::triggered, this, [this, name = version.name, current] {
            const auto answer = QMessageBox::question(this, core::L(QStringLiteral("project.deleteVersionQuestion")),
                core::L(QStringLiteral("project.deleteNameEverythingAlreadyPartVersion"), {{QStringLiteral("name"), name}, {QStringLiteral("version"), current}}),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer == QMessageBox::Yes)
                whenSucceeded(this, m_backend.deleteVersion(name), [this] {
                    m_versionsLoadedFor.clear();
                    onStatusChanged();
                });
        });
    }
    if (remove->isEmpty())
        remove->addAction(core::L(QStringLiteral("project.noOtherVersions")))->setEnabled(false);
}

void RepositoryPage::bringIn(const QString &name)
{
    const QString current = m_state.status().versionName;
    BringInDialog dialog(m_backend, name, current, this);
    if (dialog.exec() == QDialog::Accepted)
        whenSucceeded(this, m_backend.bringInVersion(name), [] {});
}

void RepositoryPage::switchVersion(const QString &name)
{
    const QString previous = m_state.status().isVisiting() ? QString() : m_state.status().versionName;
    whenSucceeded(this, m_backend.switchVersion(name), [this, name, previous] {
        if (previous.isEmpty())
            return;
        showUndo(core::L(QStringLiteral("project.youreNowWorkingNameUnsavedWork"), {{QStringLiteral("name"), name}, {QStringLiteral("previousVersion"), previous}}),
                 [this, previous] { whenSucceeded(this, m_backend.switchVersion(previous), [] {}); });
    });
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
    const QString current = m_state.status().versionName;
    const QString name = VersionNameDialog::ask(this, core::L(QStringLiteral("project.renameVersion")), core::L(QStringLiteral("project.newNameVersion"), {{QStringLiteral("version"), current}}), current,
                                                core::L(QStringLiteral("project.rename")));
    if (!name.isEmpty())
        whenSucceeded(this, m_backend.renameVersion(current, name), [] {});
}

void RepositoryPage::updateSyncButton()
{
    using Action = core::SyncAdvice::Action;
    using Blocker = core::SyncAdvice::Blocker;
    const core::SyncAdvice advice = core::adviseSync(m_state.status());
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
        label = core::L(QStringLiteral("project.upDate"));
        tip = core::L(QStringLiteral("project.everythingSavedOnlineHaveEveryonesChanges"));
        icon = QStringLiteral("up-to-date");
        break;
    }
    // The picture says the same thing as the words, so the button reads at a glance and still reads
    // for someone who can't tell the colours apart (docs/07).
    m_sync->setIconName(icon);
    // Once everything is up to date the button stops shouting; it still checks when pressed.
    m_sync->setVariant(advice.action == Action::UpToDate ? PillButton::Variant::Secondary : PillButton::Variant::Primary);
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
    m_sync->setText(label);
    m_sync->setToolTip(tip);
    m_sync->setEnabled(advice.enabled());
}

void RepositoryPage::onSyncClicked()
{
    const core::RepoStatus &status = m_state.status();
    if (core::adviseSync(status).action == core::SyncAdvice::Action::PublishProject) {
        PublishDialog dialog(m_backend, m_session, this);
        dialog.exec();
        return;
    }
    if (status.remoteUrl.contains(QLatin1StringView("github.com"), Qt::CaseInsensitive) && !m_session.isSignedIn()
        && !SignInDialog::ensureSignedIn(m_session, this, core::L(QStringLiteral("project.projectGithubSignGiteaseSync")))) {
        return;
    }
    startSync();
}

void RepositoryPage::startSync()
{
    onFinished(this, m_backend.sync(), [this] {
        m_lastCheckProblem.clear();
        if (m_state.status().needsDecisions())
            m_tabBar->setCurrentIndex(ChangesTab);
        updateSyncButton();
    }, [this](const core::UserFacingError &error) {
        if (offerBigFileStorage(error))
            return; // the offer was taken: the files are stored separately and the upload ran again
        if (error.isError())
            ErrorDialog::showError(error, this);
    });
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

void RepositoryPage::checkOnline()
{
    const core::RepoStatus &status = m_state.status();
    if (!m_state.isOpen() || !status.hasOnlineCopy() || status.needsDecisions())
        return;
    m_backend.refreshLocks(); // who is working on which big file; quiet, never shows an error
    // Quiet: problems only show up in the sync button's tooltip.
    onFinished(this, m_backend.checkOnline(), [this] {
        m_lastCheckProblem.clear();
        updateSyncButton();
    }, [this](const core::UserFacingError &error) {
        m_lastCheckProblem = error.title();
        updateSyncButton();
    });
}

void RepositoryPage::showUndo(const QString &message, std::function<void()> undo)
{
    m_undoNotice->setText(message);
    m_undoNotice->clearButtons();
    QPushButton *button = m_undoNotice->addButton(core::L(QStringLiteral("project.undo")));
    button->setIcon(themeIcon(QStringLiteral("undo")));
    connect(button, &QPushButton::clicked, this, [this, undo = std::move(undo)] {
        m_undoNotice->hide();
        // Undo is itself an operation, and it must not be the one that hides its own bar first.
        m_undoRunning = true;
        undo();
        m_undoRunning = false;
    });
    QPushButton *dismiss = m_undoNotice->addButton(core::L(QStringLiteral("project.ok")));
    connect(dismiss, &QPushButton::clicked, m_undoNotice, &QWidget::hide);
    m_undoNotice->show();
}

} // namespace gitease::ui
