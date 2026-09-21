#include "ui/pages/RepositoryPage.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Icons.h"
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
#include "ui/widgets/AccountButton.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/views/ChangesView.h"
#include "ui/views/PutAsideView.h"
#include "ui/views/HelpView.h"
#include "ui/views/TimelineView.h"
#include "ui/widgets/BigTabBar.h"
#include "ui/widgets/NoticeBar.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QApplication>
#include <QComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

constexpr int kVersionRole = Qt::UserRole + 1;   // version name to switch to
constexpr int kNewVersionRole = Qt::UserRole + 2; // the "Start a new version…" entry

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
    , m_backend(backend)
    , m_state(*backend.state())
    , m_session(session)
    , m_sync(new QPushButton(this))
    , m_checkTimer(new QTimer(this))
    , m_projectName(new QLabel(this))
    , m_projectPath(new QLabel(this))
    , m_versionPicker(new QComboBox(this))
    , m_newVersion(new QPushButton(core::L(QStringLiteral("project.newVersionMore")), this))
    , m_bringIn(new QPushButton(core::L(QStringLiteral("project.bringChangesMore")), this))
    , m_bringInMenu(new QMenu(this))
    , m_more(new QPushButton(core::L(QStringLiteral("project.more")), this))
    , m_moreMenu(new QMenu(this))
    , m_versionHint(new QLabel(this))
    , m_visitNotice(new NoticeBar(NoticeBar::Tone::Info, this))
    , m_decisionNotice(new NoticeBar(NoticeBar::Tone::Warning, this))
    , m_undoNotice(new NoticeBar(NoticeBar::Tone::Neutral, this))
    , m_tabBar(new BigTabBar(this))
    , m_pages(new QStackedWidget(this))
    , m_changes(new ChangesView(backend, platform, settings,
                                [this](const QString &message, std::function<void()> undo) { showUndo(message, std::move(undo)); },
                                m_pages))
    , m_history(new TimelineView(backend, platform, TimelineView::Mode::CurrentVersion, settings, m_pages))
    , m_allVersions(new TimelineView(backend, platform, TimelineView::Mode::AllVersions, settings, m_pages))
    , m_putAside(new PutAsideView(backend, settings, m_pages))
    , m_help(new HelpView(backend, m_pages))
{
    // ---- Project name ----
    QFont nameFont = themeFont(QStringLiteral("title"));
    nameFont.setBold(true);
    m_projectName->setFont(nameFont);
    m_projectPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_projectPath->setForegroundRole(QPalette::PlaceholderText);
    m_projectPath->setFont(themeFont(QStringLiteral("sm")));

    auto *showFolder = new QPushButton(core::L(QStringLiteral("project.openProjectFolder")), this);
    showFolder->setIcon(themeIcon(QStringLiteral("open-folder")));
    showFolder->setToolTip(core::L(QStringLiteral("project.showProjectsFilesFileManager")));
    connect(showFolder, &QPushButton::clicked, this, [this, &platform] { platform.revealInFileManager(m_state.root()); });

    auto *headerText = new QVBoxLayout;
    headerText->setSpacing(0);
    headerText->addWidget(m_projectName);
    headerText->addWidget(m_projectPath);
    auto *header = new QHBoxLayout;
    header->addLayout(headerText, 1);
    header->addWidget(showFolder, 0, Qt::AlignTop);
    header->addWidget(new AccountButton(session, this), 0, Qt::AlignTop);

    // ---- Version bar: which version you're on, and what you can do with versions ----
    auto *versionBar = new QWidget(this);
    versionBar->setObjectName(QStringLiteral("versionBar"));
    versionBar->setAttribute(Qt::WA_StyledBackground);
    versionBar->setStyleSheet(QStringLiteral("#versionBar { %1 }")
        .arg(Theme::instance().tintedBoxCss(QStringLiteral("color.surface.raisedTint"),
                                            QStringLiteral("alpha.panelFill"),
                                            QStringLiteral("alpha.panelBorder"),
                                            QStringLiteral("lg"))));

    auto *workingOn = new QLabel(core::L(QStringLiteral("project.youreWorking")), versionBar);
    QFont workingOnFont = themeFont(QStringLiteral("lg"));
    workingOnFont.setBold(true);
    workingOn->setFont(workingOnFont);

    QFont pickerFont = themeFont(QStringLiteral("lg"));
    pickerFont.setBold(true);
    m_versionPicker->setFont(pickerFont);
    m_versionPicker->setMinimumWidth(260);
    m_versionPicker->setIconSize(QSize(14, 14));
    m_versionPicker->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_versionPicker->setToolTip(core::L(QStringLiteral("project.pickVersionSwitchUnsavedWorkKept")));
    connect(m_versionPicker, &QComboBox::activated, this, &RepositoryPage::onVersionPicked);

    m_newVersion->setIcon(themeIcon(QStringLiteral("new-version")));
    m_newVersion->setToolTip(core::L(QStringLiteral("project.tryIdeaWithoutChangingVersionYoure")));
    connect(m_newVersion, &QPushButton::clicked, this, &RepositoryPage::startNewVersion);

    m_bringIn->setIcon(themeIcon(QStringLiteral("bring-in")));
    m_bringIn->setMenu(m_bringInMenu);
    m_bringIn->setToolTip(core::L(QStringLiteral("project.copySnapshotsAnotherVersionIntoOne")));
    connect(m_bringInMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildBringInMenu);

    m_more->setMenu(m_moreMenu);
    m_moreMenu->setToolTipsVisible(true);
    connect(m_moreMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildMoreMenu);

    m_versionHint->setWordWrap(true);
    m_versionHint->setForegroundRole(QPalette::PlaceholderText);

    auto *versionRow = new QHBoxLayout;
    versionRow->addWidget(workingOn);
    versionRow->addWidget(m_versionPicker);
    versionRow->addSpacing(12);
    versionRow->addWidget(m_newVersion);
    versionRow->addWidget(m_bringIn);
    versionRow->addWidget(m_more);
    versionRow->addStretch();
    QFont syncFont = themeFont(QStringLiteral("lg"));
    syncFont.setBold(true);
    m_sync->setFont(syncFont);
    m_sync->setMinimumHeight(m_sync->sizeHint().height() * 4 / 3);
    m_sync->setMinimumWidth(200);
    connect(m_sync, &QPushButton::clicked, this, &RepositoryPage::onSyncClicked);
    versionRow->addWidget(m_sync);
    auto *versionLayout = new QVBoxLayout(versionBar);
    versionLayout->setContentsMargins(themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")),
                                      themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")));
    versionLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    versionLayout->addLayout(versionRow);
    versionLayout->addWidget(m_versionHint);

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
    m_pages->addWidget(m_changes);
    m_pages->addWidget(m_history);
    m_pages->addWidget(m_allVersions);
    m_pages->addWidget(m_putAside);
    m_pages->addWidget(m_help);
    connect(m_tabBar, &BigTabBar::currentChanged, this, &RepositoryPage::showTab);
    const QList<QKeySequence> tabKeys{QKeySequence(Qt::CTRL | Qt::Key_1), QKeySequence(Qt::CTRL | Qt::Key_2),
                                      QKeySequence(Qt::CTRL | Qt::Key_3), QKeySequence(Qt::CTRL | Qt::Key_4),
                                      QKeySequence(Qt::CTRL | Qt::Key_5)};
    for (int i = 0; i < tabKeys.size(); ++i)
        connect(new QShortcut(tabKeys[i], this), &QShortcut::activated, this, [this, i] { m_tabBar->setCurrentIndex(i); });

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(versionBar);
    layout->addWidget(m_visitNotice);
    layout->addWidget(m_decisionNotice);
    layout->addWidget(m_undoNotice);
    layout->addSpacing(4);
    layout->addWidget(m_tabBar);
    layout->addWidget(m_pages, 1);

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
    onOpened();
}

void RepositoryPage::onOpened()
{
    const QString root = m_state.root();
    m_projectName->setText(QFileInfo(root).fileName());
    // Short enough to read in one look; the whole path is a hover away for anyone who wants it.
    m_projectPath->setText(core::PathUtils::shortPath(root));
    m_projectPath->setToolTip(core::PathUtils::displayPath(root));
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
    m_pages->setCurrentIndex(index);
    m_history->setActive(index == HistoryTab);
    m_allVersions->setActive(index == AllVersionsTab);
}

void RepositoryPage::updateTabs()
{
    const core::RepoStatus &status = m_state.status();
    const qsizetype changed = status.files.size();
    m_tabBar->setBadge(ChangesTab, changed > 0 ? QString::number(changed) : QString(), true);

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
    const QSignalBlocker blocker(m_versionPicker);
    m_versionPicker->clear();

    if (!status.hasFirstSnapshot()) {
        m_versionPicker->addItem(core::L(QStringLiteral("project.nothingSavedYet")));
        m_versionPicker->setEnabled(false);
        m_newVersion->setEnabled(false);
        m_bringIn->setEnabled(false);
        m_more->setEnabled(false);
        updateVersionHint();
        return;
    }

    QStringList names;
    for (const core::VersionInfo &version : std::as_const(m_versions))
        names.append(version.name);
    if (!status.versionName.isEmpty() && !names.contains(status.versionName))
        names.append(status.versionName); // the list is still loading
    const QHash<QString, int> colors = core::versionColors(names);

    if (status.isVisiting()) {
        m_versionPicker->addItem(colorDot(palette().color(QPalette::PlaceholderText), true), core::L(QStringLiteral("project.oldSnapshotLookingBack")));
        m_versionPicker->setItemData(0, core::L(QStringLiteral("project.filesLookLikeOldSnapshotRight")), Qt::ToolTipRole);
    }
    for (const QString &name : std::as_const(names)) {
        m_versionPicker->addItem(colorDot(TimelineDelegate::laneColor(colors.value(name))), name);
        m_versionPicker->setItemData(m_versionPicker->count() - 1, name, kVersionRole);
        if (name == status.versionName && !status.detached)
            m_versionPicker->setCurrentIndex(m_versionPicker->count() - 1);
    }
    m_versionPicker->insertSeparator(m_versionPicker->count());
    m_versionPicker->addItem(core::L(QStringLiteral("project.startNewVersionMore")));
    m_versionPicker->setItemData(m_versionPicker->count() - 1, true, kNewVersionRole);
    if (status.isVisiting())
        m_versionPicker->setCurrentIndex(0);

    const bool deciding = status.needsDecisions();
    m_versionPicker->setEnabled(!deciding);
    m_newVersion->setEnabled(!deciding);
    m_bringIn->setEnabled(!deciding && !status.isVisiting() && names.size() > 1);
    m_bringIn->setToolTip(names.size() > 1 ? core::L(QStringLiteral("project.copySnapshotsAnotherVersionIntoOne"))
                                           : core::L(QStringLiteral("project.onlyOneVersionFarTheresNothing")));
    m_more->setEnabled(!deciding);
    updateVersionHint();
}

void RepositoryPage::onVersionPicked(int index)
{
    const bool wantsNew = m_versionPicker->itemData(index, kNewVersionRole).toBool();
    const QString name = m_versionPicker->itemData(index, kVersionRole).toString();
    rebuildVersionPicker(); // show where you really are until the switch has happened
    if (wantsNew) {
        startNewVersion();
        return;
    }
    const core::RepoStatus &status = m_state.status();
    if (!name.isEmpty() && (status.detached || name != status.versionName))
        switchVersion(name);
}

void RepositoryPage::updateVersionHint()
{
    const core::RepoStatus &status = m_state.status();
    QString hint;
    if (!status.hasFirstSnapshot())
        hint = core::L(QStringLiteral("project.saveFirstSnapshotChangedFilesAfter"));
    else if (status.needsDecisions())
        hint = core::L(QStringLiteral("project.finishDecidingAboutFilesBelowFirst"));
    else if (status.isVisiting())
        hint = core::L(QStringLiteral("project.wentBackTimePickVersionList"));
    else if (m_versions.size() <= 1)
        hint = core::L(QStringLiteral("project.wantTryIdeaWithoutChangingVersion"), {{QStringLiteral("version"), status.versionName}});
    else
        hint = core::L(QStringLiteral("project.switchPickAnotherVersionListUnsaved"), {{QStringLiteral("version"), status.versionName}});
    m_versionHint->setText(hint);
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
    m_sync->setIcon(themeIcon(icon));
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
