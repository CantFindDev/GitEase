#include "ui/pages/RepositoryPage.h"

#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/lfs/BigFiles.h"
#include "core/model/SyncAdvice.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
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
                               QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_session(session)
    , m_sync(new QPushButton(this))
    , m_checkTimer(new QTimer(this))
    , m_projectName(new QLabel(this))
    , m_projectPath(new QLabel(this))
    , m_versionPicker(new QComboBox(this))
    , m_newVersion(new QPushButton(tr("+  New version…"), this))
    , m_bringIn(new QPushButton(tr("Bring in changes from…"), this))
    , m_bringInMenu(new QMenu(this))
    , m_more(new QPushButton(tr("More"), this))
    , m_moreMenu(new QMenu(this))
    , m_versionHint(new QLabel(this))
    , m_visitNotice(new NoticeBar(NoticeBar::Tone::Info, this))
    , m_decisionNotice(new NoticeBar(NoticeBar::Tone::Warning, this))
    , m_undoNotice(new NoticeBar(NoticeBar::Tone::Neutral, this))
    , m_undoTimer(new QTimer(this))
    , m_tabBar(new BigTabBar(this))
    , m_pages(new QStackedWidget(this))
    , m_changes(new ChangesView(backend, platform,
                                [this](const QString &message, std::function<void()> undo) { showUndo(message, std::move(undo)); },
                                m_pages))
    , m_history(new TimelineView(backend, platform, TimelineView::Mode::CurrentVersion, m_pages))
    , m_allVersions(new TimelineView(backend, platform, TimelineView::Mode::AllVersions, m_pages))
    , m_putAside(new PutAsideView(backend, m_pages))
    , m_help(new HelpView(backend, m_pages))
{
    // ---- Project name ----
    QFont nameFont = m_projectName->font();
    nameFont.setBold(true);
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.5);
    m_projectName->setFont(nameFont);
    m_projectPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_projectPath->setForegroundRole(QPalette::PlaceholderText);

    auto *showFolder = new QPushButton(tr("Open project folder"), this);
    showFolder->setToolTip(tr("Show this project's files in your file manager."));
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
    versionBar->setStyleSheet(QStringLiteral("#versionBar { background: rgba(128,128,128,0.10); "
                                             "border: 1px solid rgba(128,128,128,0.35); border-radius: 8px; }"));

    auto *workingOn = new QLabel(tr("You're working on:"), versionBar);
    QFont workingOnFont = workingOn->font();
    workingOnFont.setBold(true);
    workingOnFont.setPointSizeF(workingOnFont.pointSizeF() * 1.1);
    workingOn->setFont(workingOnFont);

    QFont pickerFont = m_versionPicker->font();
    pickerFont.setPointSizeF(pickerFont.pointSizeF() * 1.15);
    pickerFont.setBold(true);
    m_versionPicker->setFont(pickerFont);
    m_versionPicker->setMinimumWidth(260);
    m_versionPicker->setIconSize(QSize(14, 14));
    m_versionPicker->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_versionPicker->setToolTip(tr("Pick a version to switch to it. Your unsaved work is kept safe and comes back "
                                   "when you return.\n(Versions are called \"branches\" in Git.)"));
    connect(m_versionPicker, &QComboBox::activated, this, &RepositoryPage::onVersionPicked);

    m_newVersion->setToolTip(tr("Try an idea without changing the version you're on. You can switch back any time."));
    connect(m_newVersion, &QPushButton::clicked, this, &RepositoryPage::startNewVersion);

    m_bringIn->setMenu(m_bringInMenu);
    m_bringIn->setToolTip(tr("Copy the snapshots of another version into the one you're working on."));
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
    QFont syncFont = m_sync->font();
    syncFont.setBold(true);
    syncFont.setPointSizeF(syncFont.pointSizeF() * 1.1);
    m_sync->setFont(syncFont);
    m_sync->setMinimumHeight(m_sync->sizeHint().height() * 4 / 3);
    m_sync->setMinimumWidth(200);
    connect(m_sync, &QPushButton::clicked, this, &RepositoryPage::onSyncClicked);
    versionRow->addWidget(m_sync);
    auto *versionLayout = new QVBoxLayout(versionBar);
    versionLayout->setContentsMargins(12, 10, 12, 8);
    versionLayout->setSpacing(4);
    versionLayout->addLayout(versionRow);
    versionLayout->addWidget(m_versionHint);

    // ---- Notices ----
    m_visitNotice->setText(tr("You went back to an old snapshot. Your files look exactly like they did back then. "
                              "Nothing newer is lost."));
    connect(m_visitNotice->addButton(tr("Return to latest")), &QPushButton::clicked, this,
            [this] { whenSucceeded(this, m_backend.returnToLatest(), [] {}); });
    connect(m_visitNotice->addButton(tr("Keep working from here…")), &QPushButton::clicked, this, &RepositoryPage::startNewVersion);
    m_visitNotice->hide();
    m_decisionNotice->hide();
    m_undoNotice->hide();
    m_undoTimer->setSingleShot(true);
    m_undoTimer->setInterval(20000);
    connect(m_undoTimer, &QTimer::timeout, m_undoNotice, &QWidget::hide);

    // ---- Tabs ----
    m_tabBar->addTab(tr("Changed files"), tr("Edit files, then save a snapshot"));
    m_tabBar->addTab(tr("History"), tr("Every snapshot of the version you're on"));
    m_tabBar->addTab(tr("All versions"), tr("Every version side by side"));
    m_tabBar->addTab(tr("Put aside"), tr("Work kept safe for later"));
    m_tabBar->addTab(tr("Help"), tr("Guide, error codes, Git commands"));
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
    m_projectPath->setText(core::PathUtils::displayPath(root));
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
        m_tabBar->setTitle(HistoryTab, tr("History"));
        m_tabBar->setHint(HistoryTab, tr("Snapshots up to the old one you went back to"));
    } else if (!status.versionName.isEmpty()) {
        m_tabBar->setTitle(HistoryTab, tr("History of \"%1\"").arg(status.versionName));
        m_tabBar->setHint(HistoryTab, tr("Every snapshot of the version you're on"));
    } else {
        m_tabBar->setTitle(HistoryTab, tr("History"));
        m_tabBar->setHint(HistoryTab, tr("Every snapshot you saved"));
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
        text = tr("Syncing \"%1\": you and someone else changed the same files. Nothing is overwritten until you decide.")
                   .arg(status.syncVersion);
    else if (!status.pendingBringBack.isEmpty())
        text = tr("Bringing work back: some files were changed in both places.");
    else if (!status.bringInVersion.isEmpty())
        text = tr("Bringing in \"%1\": some files were changed in both versions.").arg(status.bringInVersion);
    else
        text = tr("Some files were changed in two places.");
    text += QLatin1Char(' ');
    text += open == 0 ? tr("Everything is decided. Choose \"Finish\" to complete it.")
          : open == 1 ? tr("Choose what to keep for the file marked \"Both changed\".")
                      : tr("Choose what to keep for the %1 files marked \"Both changed\".").arg(open);
    m_decisionNotice->setText(text);
    m_decisionNotice->clearButtons();
    QPushButton *finish = m_decisionNotice->addButton(tr("Finish"));
    finish->setEnabled(open == 0);
    connect(finish, &QPushButton::clicked, this, [this] { whenSucceeded(this, m_backend.finishDecisions(), [] {}); });
    QPushButton *cancel = m_decisionNotice->addButton(tr("Cancel and go back"));
    connect(cancel, &QPushButton::clicked, this, [this] {
        const auto answer = QMessageBox::question(this, tr("Cancel and go back?"),
                                                  tr("Everything goes back to how it was before this started. Your unsaved "
                                                     "work is kept safe."),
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
        m_versionPicker->addItem(tr("Nothing saved yet"));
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
        m_versionPicker->addItem(colorDot(palette().color(QPalette::PlaceholderText), true), tr("An old snapshot (looking back)"));
        m_versionPicker->setItemData(0, tr("Your files look like an old snapshot right now."), Qt::ToolTipRole);
    }
    for (const QString &name : std::as_const(names)) {
        m_versionPicker->addItem(colorDot(TimelineDelegate::laneColor(colors.value(name))), name);
        m_versionPicker->setItemData(m_versionPicker->count() - 1, name, kVersionRole);
        if (name == status.versionName && !status.detached)
            m_versionPicker->setCurrentIndex(m_versionPicker->count() - 1);
    }
    m_versionPicker->insertSeparator(m_versionPicker->count());
    m_versionPicker->addItem(tr("+  Start a new version…"));
    m_versionPicker->setItemData(m_versionPicker->count() - 1, true, kNewVersionRole);
    if (status.isVisiting())
        m_versionPicker->setCurrentIndex(0);

    const bool deciding = status.needsDecisions();
    m_versionPicker->setEnabled(!deciding);
    m_newVersion->setEnabled(!deciding);
    m_bringIn->setEnabled(!deciding && !status.isVisiting() && names.size() > 1);
    m_bringIn->setToolTip(names.size() > 1 ? tr("Copy the snapshots of another version into the one you're working on.")
                                           : tr("There is only one version so far, so there's nothing to bring in."));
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
        hint = tr("Save your first snapshot in \"Changed files\". After that you can make versions to try ideas.");
    else if (status.needsDecisions())
        hint = tr("Finish deciding about the files below first (or cancel), then you can switch versions again.");
    else if (status.isVisiting())
        hint = tr("You went back in time. Pick a version from the list to go back to it, or keep working from here "
                  "as a new version.");
    else if (m_versions.size() <= 1)
        hint = tr("Want to try an idea without changing \"%1\"? Click \"New version\". You can always come back "
                  "to \"%1\" with the list.").arg(status.versionName);
    else
        hint = tr("To switch, pick another version from the list. Your unsaved work stays with \"%1\" and comes back "
                  "when you return.").arg(status.versionName);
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
                                                   tr("\"%1\" into \"%2\"…").arg(version.name, current));
        connect(action, &QAction::triggered, this, [this, name = version.name] { bringIn(name); });
    }
    if (m_bringInMenu->isEmpty())
        m_bringInMenu->addAction(tr("No other versions yet"))->setEnabled(false);
}

void RepositoryPage::rebuildMoreMenu()
{
    m_moreMenu->clear();
    const core::RepoStatus &status = m_state.status();
    const QString current = status.detached ? QString() : status.versionName;

    QAction *rename = m_moreMenu->addAction(current.isEmpty() ? tr("Rename this version…")
                                                              : tr("Rename \"%1\"…").arg(current));
    rename->setEnabled(!current.isEmpty());
    connect(rename, &QAction::triggered, this, &RepositoryPage::renameCurrentVersion);

    QAction *bigFiles = m_moreMenu->addAction(tr("Big files (photos, video, 3D)…"));
    bigFiles->setToolTip(tr("Keep huge files out of the history so the project stays quick."));
    connect(bigFiles, &QAction::triggered, this, [this] {
        LargeFilesDialog dialog(m_backend, this);
        if (dialog.exec() == QDialog::Accepted)
            m_backend.refreshLocks();
    });

    m_moreMenu->addSeparator();
    QMenu *remove = m_moreMenu->addMenu(tr("Delete a version"));
    remove->setToolTipsVisible(true);
    for (const core::VersionInfo &version : std::as_const(m_versions)) {
        if (version.isCurrent)
            continue;
        QAction *del = remove->addAction(version.name);
        del->setEnabled(version.isMergedIntoCurrent);
        del->setToolTip(version.isMergedIntoCurrent
                            ? tr("Everything in it is already part of \"%1\", so nothing is lost.").arg(current)
                            : tr("It has snapshots that aren't in \"%1\" yet. Bring it in first.").arg(current));
        connect(del, &QAction::triggered, this, [this, name = version.name, current] {
            const auto answer = QMessageBox::question(this, tr("Delete version?"),
                tr("Delete \"%1\"? Everything in it is already part of \"%2\".").arg(name, current),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer == QMessageBox::Yes)
                whenSucceeded(this, m_backend.deleteVersion(name), [this] {
                    m_versionsLoadedFor.clear();
                    onStatusChanged();
                });
        });
    }
    if (remove->isEmpty())
        remove->addAction(tr("No other versions"))->setEnabled(false);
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
        showUndo(tr("You're now working on \"%1\". Your unsaved work from \"%2\" is kept for when you come back.").arg(name, previous),
                 [this, previous] { whenSucceeded(this, m_backend.switchVersion(previous), [] {}); });
    });
}

void RepositoryPage::startNewVersion()
{
    const bool visiting = m_state.status().isVisiting();
    const QString name = VersionNameDialog::ask(this, tr("Start a new version"),
        visiting ? tr("Keep working from this old snapshot as a new version. Nothing in your other versions changes.")
                 : tr("A new version starts from where you are now and keeps your unsaved work. \"%1\" stays exactly as it is.")
                       .arg(m_state.status().versionName),
        QStringLiteral("new-version"), tr("Start version"));
    if (!name.isEmpty())
        whenSucceeded(this, m_backend.createVersion(name), [] {});
}

void RepositoryPage::renameCurrentVersion()
{
    const QString current = m_state.status().versionName;
    const QString name = VersionNameDialog::ask(this, tr("Rename version"), tr("New name for \"%1\":").arg(current), current,
                                                tr("Rename"));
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
    switch (advice.action) {
    case Action::None:
        label = tr("⬆  Publish");
        break;
    case Action::PublishProject:
        label = tr("⬆  Publish to GitHub…");
        tip = tr("Put this project online so it's backed up and your team can work on it.");
        break;
    case Action::PublishVersion:
        label = tr("⬆  Publish this version");
        tip = tr("This version is only on this computer so far. Upload it so others can see it.");
        break;
    case Action::Upload:
        label = advice.toUpload == 1 ? tr("⬆  Publish 1 snapshot") : tr("⬆  Publish %1 snapshots").arg(advice.toUpload);
        tip = tr("Upload the snapshots you saved so your team gets them.");
        break;
    case Action::Download:
        label = advice.toDownload == 1 ? tr("⬇  Get 1 new change") : tr("⬇  Get %1 new changes").arg(advice.toDownload);
        tip = tr("Others saved new snapshots online. Get them into your project folder.");
        break;
    case Action::Both:
        label = tr("⇅  Sync: get %1, publish %2").arg(advice.toDownload).arg(advice.toUpload);
        tip = tr("First your team's new snapshots come in, then yours are placed after them and uploaded. Nobody's work is overwritten.");
        break;
    case Action::UpToDate:
        label = tr("✓  Up to date");
        tip = tr("Everything you saved is online and you have everyone's changes. Click to check again.");
        break;
    }
    switch (advice.blocker) {
    case Blocker::None:
        break;
    case Blocker::NoSnapshot:
        tip = tr("Save your first snapshot, then you can publish it.");
        break;
    case Blocker::Visiting:
        tip = tr("You're looking at an old snapshot. Return to the latest first.");
        break;
    case Blocker::Deciding:
        tip = tr("Decide about the files that were changed in two places first.");
        break;
    }
    if (m_state.status().hasUnsavedChanges() && advice.enabled())
        tip += QLatin1Char('\n') + tr("Unsaved changes stay on this computer until you save them as a snapshot.");
    if (!m_lastCheckProblem.isEmpty() && advice.enabled())
        tip += QLatin1Char('\n') + tr("Last check for new changes didn't work: %1").arg(m_lastCheckProblem);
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
        && !SignInDialog::ensureSignedIn(m_session, this, tr("This project is on GitHub. Sign in so GitEase can sync it."))) {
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
    QPushButton *button = m_undoNotice->addButton(tr("Undo"));
    connect(button, &QPushButton::clicked, this, [this, undo = std::move(undo)] {
        m_undoNotice->hide();
        undo();
    });
    QPushButton *dismiss = m_undoNotice->addButton(tr("OK"));
    connect(dismiss, &QPushButton::clicked, m_undoNotice, &QWidget::hide);
    m_undoNotice->show();
    m_undoTimer->start();
}

} // namespace gitease::ui
