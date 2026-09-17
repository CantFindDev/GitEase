#include "ui/views/TimelineView.h"

#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/history/VersionCards.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "core/model/VersionNames.h"
#include "ui/KeptWorkText.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BringInDialog.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/views/PutAsideView.h"
#include "ui/models/TimelineModel.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/widgets/VersionCardsWidget.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

QModelIndex firstFile(const core::FileTreeModel &model, const QModelIndex &parent = {})
{
    for (int row = 0; row < model.rowCount(parent); ++row) {
        const QModelIndex index = model.index(row, 0, parent);
        if (!index.data(core::FileTreeModel::IsFolderRole).toBool())
            return index;
        if (const QModelIndex inside = firstFile(model, index); inside.isValid())
            return inside;
    }
    return {};
}

QString colored(const QString &text, int colorIndex)
{
    return QStringLiteral("<span style=\"color:%1\">%2</span>")
        .arg(TimelineDelegate::laneColor(colorIndex).name(), text.toHtmlEscaped());
}

} // namespace

TimelineView::TimelineView(core::IGitBackend &backend, const platform::IPlatform &, Mode mode, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_mode(mode)
    , m_model(new TimelineModel(this))
    , m_files(new core::FileTreeModel(/*checkable=*/false, this))
    , m_heading(new QLabel(this))
    , m_stack(new QStackedWidget(this))
    , m_list(new QListView(m_stack))
    , m_emptyState(new QLabel(m_stack))
    , m_snapshotTitle(new QLabel(this))
    , m_snapshotDetails(new QLabel(this))
    , m_actions(new QWidget(this))
    , m_actionsLayout(new QHBoxLayout(m_actions))
    , m_filesLabel(new QLabel(this))
    , m_fileTree(new QTreeView(this))
    , m_restore(new QPushButton(tr("Restore this file to how it was here…"), this))
    , m_preview(new DiffView(this))
{
    // ---- Left: what this list is + the snapshots ----
    m_heading->setTextFormat(Qt::RichText);
    m_heading->setWordWrap(true);

    m_list->setModel(m_model);
    m_list->setItemDelegate(new TimelineDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, &TimelineView::showSnapshot);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QListView::customContextMenuRequested, this, &TimelineView::showTimelineMenu);

    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setWordWrap(true);
    m_emptyState->setForegroundRole(QPalette::PlaceholderText);
    if (m_mode == Mode::AllVersions) {
        m_cards = new VersionCardsWidget(m_stack);
        m_list->hide();
        m_stack->addWidget(m_cards);
        connect(m_cards, &VersionCardsWidget::rowSelected, this, [this](int row) { showSnapshot(m_model->index(row)); });
        connect(m_cards, &VersionCardsWidget::rowMenuRequested, this, &TimelineView::showRowMenu);
        connect(m_cards, &VersionCardsWidget::switchRequested, this, &TimelineView::switchTo);
        connect(m_cards, &VersionCardsWidget::bringInRequested, this, &TimelineView::bringIn);
    } else {
        m_stack->addWidget(m_list);
    }
    m_stack->addWidget(m_emptyState);

    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(m_heading);
    leftLayout->addWidget(m_stack, 1);

    // ---- Right: the selected snapshot, what you can do with it, its files and a preview ----
    QFont titleFont = m_snapshotTitle->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.2);
    m_snapshotTitle->setFont(titleFont);
    m_snapshotTitle->setWordWrap(true);
    m_snapshotDetails->setWordWrap(true);
    m_snapshotDetails->setForegroundRole(QPalette::PlaceholderText);
    m_snapshotDetails->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_actionsLayout->setContentsMargins(0, 4, 0, 4);

    QFont filesFont = m_filesLabel->font();
    filesFont.setBold(true);
    m_filesLabel->setFont(filesFont);

    m_fileTree->setModel(m_files);
    m_fileTree->setItemDelegate(new FileTreeDelegate(m_fileTree));
    m_fileTree->setHeaderHidden(true);
    m_fileTree->setUniformRowHeights(true);
    m_fileTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_fileTree->selectionModel(), &QItemSelectionModel::currentChanged, this, &TimelineView::showFilePreview);
    connect(m_fileTree, &QTreeView::customContextMenuRequested, this, &TimelineView::showFileContextMenu);
    connect(m_files, &QAbstractItemModel::modelReset, m_fileTree, &QTreeView::expandAll);

    m_restore->setToolTip(tr("Make the selected file look exactly like it did in this snapshot. "
                             "It's saved as a new snapshot, so nothing is lost."));
    m_restore->setEnabled(false);
    connect(m_restore, &QPushButton::clicked, this, [this] {
        if (const core::FileChange *file = m_files->fileAt(m_fileTree->currentIndex()))
            confirmAndRestore(*file);
    });
    auto *restoreRow = new QHBoxLayout;
    restoreRow->addStretch();
    restoreRow->addWidget(m_restore);

    auto *details = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->addWidget(m_snapshotTitle);
    detailsLayout->addWidget(m_snapshotDetails);
    detailsLayout->addWidget(m_actions);
    detailsLayout->addWidget(m_filesLabel);
    detailsLayout->addWidget(m_fileTree, 1);
    detailsLayout->addLayout(restoreRow);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    if (m_mode == Mode::AllVersions) {
        // Cards across the top; the selected snapshot's details and preview side by side underneath.
        auto *bottom = new QSplitter(Qt::Horizontal, this);
        bottom->addWidget(details);
        bottom->addWidget(m_preview);
        bottom->setStretchFactor(0, 2);
        bottom->setStretchFactor(1, 3);
        bottom->setChildrenCollapsible(false);
        auto *splitter = new QSplitter(Qt::Vertical, this);
        splitter->addWidget(left);
        splitter->addWidget(bottom);
        splitter->setStretchFactor(0, 3);
        splitter->setStretchFactor(1, 2);
        splitter->setChildrenCollapsible(false);
        layout->addWidget(splitter);
    } else {
        auto *right = new QSplitter(Qt::Vertical, this);
        right->addWidget(details);
        right->addWidget(m_preview);
        right->setStretchFactor(0, 2);
        right->setStretchFactor(1, 3);
        right->setChildrenCollapsible(false);

        auto *splitter = new QSplitter(Qt::Horizontal, this);
        splitter->addWidget(left);
        splitter->addWidget(right);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 1);
        splitter->setChildrenCollapsible(false);
        layout->addWidget(splitter);
    }

    connect(&m_state, &core::RepositoryState::opened, this, &TimelineView::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &TimelineView::onStatusChanged);
    connect(&m_state, &core::RepositoryState::putAsideChanged, this, [this] {
        m_needsReload = true; // red rows for kept work
        reloadIfNeeded();
    });
    onOpened();
}

void TimelineView::setActive(bool active)
{
    m_active = active;
    reloadIfNeeded();
}

void TimelineView::onOpened()
{
    m_needsReload = true;
    m_lastHead.clear();
    m_lastVersion.clear();
    m_snapshot = {};
    m_showingKept = false;
    m_selectedFilePath.clear();
    ++m_request;
    m_model->setTimeline({});
    m_files->setFiles({});
    m_snapshotTitle->clear();
    m_snapshotDetails->clear();
    m_filesLabel->clear();
    rebuildActionButtons(-1);
    m_preview->showMessage(tr("Click a snapshot to see what changed in it"));
    updateHeading();
    reloadIfNeeded();
}

void TimelineView::onStatusChanged()
{
    // A new snapshot, bringing changes in or a different version all move the current snapshot.
    const core::RepoStatus &status = m_state.status();
    if (status.headCommit != m_lastHead || status.versionName != m_lastVersion) {
        m_lastHead = status.headCommit;
        m_lastVersion = status.versionName;
        m_needsReload = true;
        reloadIfNeeded();
    }
}

void TimelineView::reloadIfNeeded()
{
    if (m_active && m_needsReload && !m_loading && m_state.isOpen() && m_state.hasStatus())
        reload();
}

void TimelineView::reload()
{
    m_needsReload = false;
    m_loading = true;
    QPointer<TimelineView> self(this);
    const bool allVersions = m_mode == Mode::AllVersions;
    const auto operation = m_backend.loadTimeline(allVersions, [self](const core::Timeline &timeline) {
        if (!self)
            return;
        const QString selected = self->m_showingKept ? self->m_kept.id : self->m_snapshot.id;
        self->m_model->setTimeline(timeline);
        self->updateHeading();
        if (timeline.isEmpty()) {
            self->m_emptyState->setText(tr("Nothing saved yet.\n\nGo to \"Changed files\", tick the files you want "
                                           "to keep and click \"Save snapshot\". Your snapshots will show up here."));
            self->m_stack->setCurrentWidget(self->m_emptyState);
            self->m_snapshot = {};
            self->m_showingKept = false;
            self->m_files->setFiles({});
            self->m_snapshotTitle->clear();
            self->m_snapshotDetails->clear();
            self->m_filesLabel->clear();
            self->rebuildActionButtons(-1);
            self->m_preview->showMessage(tr("Nothing to show yet"));
            return;
        }
        self->m_stack->setCurrentWidget(self->m_cards ? static_cast<QWidget *>(self->m_cards) : self->m_list);
        if (self->m_cards) {
            self->m_versions.clear();
            self->showCards(); // right away with what's known; again once the version details are in
            whenSucceeded(self, self->m_backend.loadVersions([self](const QList<core::VersionInfo> &versions) {
                if (self)
                    self->m_versions = versions;
            }), [self] {
                if (self)
                    self->showCards();
            });
        }
        // Keep the selection; otherwise start where the project folder is right now.
        int row = self->m_model->rowForSnapshot(selected);
        if (row < 0)
            row = std::max(0, timeline.headRow);
        self->selectRow(row);
    });
    onFinished(this, operation,
        [this] {
            m_loading = false;
            reloadIfNeeded(); // something changed while loading
        },
        [this](const core::UserFacingError &error) {
            m_loading = false;
            if (error.isError()) {
                m_emptyState->setText(QStringLiteral("%1\n%2").arg(error.title, error.message));
                m_stack->setCurrentWidget(m_emptyState);
            }
        });
}

void TimelineView::selectRow(int row)
{
    if (m_cards) {
        m_cards->selectRow(row);
        return;
    }
    const QModelIndex index = m_model->index(row);
    if (m_list->currentIndex() == index)
        showSnapshot(index); // same row number, but the row may show something else now
    else
        m_list->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    m_list->scrollTo(index);
}

void TimelineView::showCards()
{
    if (!m_cards)
        return;
    const core::RepoStatus &status = m_state.status();
    QList<core::VersionInfo> versions = m_versions;
    if (versions.isEmpty()) {
        // Not loaded yet: the versions the timeline knows about.
        for (const core::TimelineLane &lane : m_model->timeline().lanes) {
            if (!lane.fromVersion)
                continue;
            core::VersionInfo info;
            info.name = lane.name;
            info.isCurrent = lane.isCurrent;
            versions.append(info);
        }
    }
    const QString current = status.detached ? QString() : status.versionName;
    const int selected = m_showingKept ? m_model->rowForSnapshot(m_kept.id) : m_model->rowForSnapshot(m_snapshot.id);
    m_cards->setCards(m_model->timeline(), core::buildVersionCards(m_model->timeline(), versions), current,
                      !status.needsDecisions() && !status.isVisiting());
    if (selected >= 0)
        m_cards->selectRow(selected);
}

void TimelineView::switchTo(const QString &version)
{
    whenSucceeded(this, m_backend.switchVersion(version), [] {});
}

void TimelineView::bringIn(const QString &version)
{
    const QString current = m_state.status().versionName;
    BringInDialog dialog(m_backend, version, current, this);
    if (dialog.exec() == QDialog::Accepted)
        whenSucceeded(this, m_backend.bringInVersion(version), [] {});
}

void TimelineView::updateHeading()
{
    const core::Timeline &timeline = m_model->timeline();
    const core::RepoStatus &status = m_state.status();
    const qsizetype snapshots = std::count_if(timeline.rows.cbegin(), timeline.rows.cend(),
                                              [](const core::TimelineRow &row) { return !row.isKept; });

    if (m_mode == Mode::CurrentVersion) {
        if (timeline.isEmpty()) {
            m_heading->setText(tr("<b>History</b>"));
            return;
        }
        const core::TimelineLane &lane = timeline.lanes.first();
        const QString count = snapshots == 1 ? tr("1 snapshot") : tr("%1 snapshots").arg(snapshots);
        const QString title = status.isVisiting() ? tr("Snapshots up to the one you went back to")
                                                  : tr("Everything saved in <b>%1</b>")
                                                        .arg(colored(QStringLiteral("● ") + lane.name, lane.colorIndex));
        m_heading->setText(tr("%1<br><span style=\"color:gray\">%2, newest at the top. Click one to see what "
                              "changed. Snapshots made in another version say where they came from.</span>")
                               .arg(title, count));
        return;
    }

    if (m_cards) {
        m_heading->setText(tr("<b>All versions</b><br><span style=\"color:gray\">Each card is one version with its own "
                              "snapshots, newest at the top. Click a snapshot to see what changed; red entries are work "
                              "that was put aside.</span>"));
        return;
    }

    // All versions: a color legend, so every lane can be matched with its version.
    QStringList legend;
    bool anyGone = false;
    for (const core::TimelineLane &lane : timeline.lanes) {
        if (lane.bottomRow < 0)
            continue;
        if (!lane.fromVersion) {
            anyGone = true;
            continue;
        }
        const QString name = lane.isCurrent ? tr("%1 (you're on this one)").arg(lane.name) : lane.name;
        const QString entry = colored(QStringLiteral("● "), lane.colorIndex) + name.toHtmlEscaped();
        legend.append(lane.isCurrent ? QStringLiteral("<b>%1</b>").arg(entry) : entry);
    }
    QString text = tr("<b>All versions</b>");
    if (!legend.isEmpty())
        text += QStringLiteral("&nbsp;&nbsp;") + legend.join(QStringLiteral("&nbsp;&nbsp;&nbsp;"));
    QStringList notes;
    notes.append(tr("Each version has its own color and line. → a version started here, ← its changes were brought in."));
    if (anyGone)
        notes.append(tr("Gray: versions that were deleted after being brought in."));
    if (std::any_of(timeline.rows.cbegin(), timeline.rows.cend(), [](const core::TimelineRow &row) { return row.isKept; }))
        notes.append(tr("Red: work that was put aside."));
    text += QStringLiteral("<br><span style=\"color:gray\">%1</span>").arg(notes.join(QLatin1Char(' ')).toHtmlEscaped());
    m_heading->setText(text);
}

void TimelineView::showSnapshot(const QModelIndex &index)
{
    const core::TimelineRow *row = m_model->rowAt(index.row());
    if (!row)
        return;
    rebuildActionButtons(index.row());
    if (row->isKept) {
        const bool sameEntry = m_showingKept && row->kept.ref == m_kept.ref;
        m_showingKept = true;
        m_kept = row->kept;
        m_snapshot = {};
        m_snapshotTitle->setText(KeptWorkText::title(m_kept));
        m_snapshotDetails->setText(tr("%1 · %2\nThese changes were never saved as a snapshot. GitEase kept them safe "
                                      "so you can bring them back.")
                                       .arg(KeptWorkText::reason(m_kept), QLocale().toString(m_kept.when, QLocale::LongFormat)));
        m_filesLabel->setText(tr("Files in this kept work:"));
        updateRestoreButton();
        if (sameEntry && !m_files->files().isEmpty())
            return;
        const int request = ++m_request;
        m_files->setFiles({});
        m_preview->showLoading();
        QPointer<TimelineView> self(this);
        onFinished(this, m_backend.loadPutAsideFiles(m_kept, [self, request](const QList<core::FileChange> &files) {
            if (!self || request != self->m_request)
                return;
            self->m_files->setFiles(files);
            const QModelIndex first = firstFile(*self->m_files);
            if (first.isValid())
                self->m_fileTree->selectionModel()->setCurrentIndex(first, QItemSelectionModel::ClearAndSelect);
        }), {}, [this, request](const core::UserFacingError &error) {
            if (error.isError() && request == m_request)
                m_preview->showMessage(error.title, error.message);
        });
        return;
    }
    const bool sameSnapshot = !m_showingKept && row->snapshot.id == m_snapshot.id;
    m_showingKept = false;
    m_snapshot = row->snapshot;

    m_snapshotTitle->setText(m_snapshot.subject);
    QString details = tr("Saved by %1 · %2").arg(m_snapshot.authorName,
                                                QLocale().toString(m_snapshot.when, QLocale::LongFormat));
    if (!row->cameFrom.isEmpty())
        details += QLatin1Char('\n') + tr("Made in the version \"%1\" and brought in later.").arg(row->cameFrom);
    const QString rest = m_snapshot.description.section(QLatin1Char('\n'), 1).trimmed();
    if (!rest.isEmpty())
        details += QStringLiteral("\n\n") + rest;
    m_snapshotDetails->setText(details);
    m_filesLabel->setText(tr("Files changed in this snapshot:"));
    updateRestoreButton();
    if (sameSnapshot && !m_files->files().isEmpty())
        return;

    const int request = ++m_request;
    m_files->setFiles({});
    m_preview->showLoading();
    QPointer<TimelineView> self(this);
    const auto operation = m_backend.loadSnapshotFiles(m_snapshot, [self, request](const QList<core::FileChange> &files) {
        if (!self || request != self->m_request)
            return;
        self->m_files->setFiles(files);
        QModelIndex target = self->m_files->indexForPath(self->m_selectedFilePath);
        if (!target.isValid())
            target = firstFile(*self->m_files);
        if (target.isValid())
            self->m_fileTree->selectionModel()->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
        else
            self->m_preview->showMessage(tr("This snapshot didn't change any files"));
    });
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title, error.message);
    });
}

void TimelineView::showFilePreview(const QModelIndex &index)
{
    updateRestoreButton();
    const core::FileChange *file = m_files->fileAt(index);
    if (!file) {
        if (index.isValid()) {
            const int count = index.data(core::FileTreeModel::FileCountRole).toInt();
            m_preview->showMessage(core::PathUtils::displayPath(index.data(core::FileTreeModel::PathRole).toString()),
                                   count == 1 ? tr("1 changed file") : tr("%1 changed files").arg(count));
        }
        return;
    }
    m_selectedFilePath = file->path;
    const int request = ++m_request;
    m_preview->showLoading();
    QPointer<TimelineView> self(this);
    const auto showResult = [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_request)
            self->m_preview->showDiff(diff);
    };
    const auto operation = m_showingKept ? m_backend.loadPutAsideDiff(m_kept, *file, showResult)
                                         : m_backend.loadSnapshotDiff(m_snapshot, *file, showResult);
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title, error.message);
    });
}

void TimelineView::updateRestoreButton()
{
    const core::FileChange *file = m_files->fileAt(m_fileTree->currentIndex());
    m_restore->setVisible(!m_showingKept);
    m_restore->setEnabled(file && !m_showingKept && file->kind != core::ChangeKind::Deleted);
}

void TimelineView::showFileContextMenu(const QPoint &position)
{
    const core::FileChange *file = m_files->fileAt(m_fileTree->indexAt(position));
    if (!file || m_showingKept)
        return;
    QMenu menu(this);
    QAction *restore = menu.addAction(tr("Restore this file to how it was here…"));
    restore->setEnabled(file->kind != core::ChangeKind::Deleted);
    if (file->kind == core::ChangeKind::Deleted)
        restore->setToolTip(tr("This snapshot deleted the file, so there is no version of it here."));
    const core::FileChange chosen = *file;
    if (menu.exec(m_fileTree->viewport()->mapToGlobal(position)) == restore)
        confirmAndRestore(chosen);
}

void TimelineView::confirmAndRestore(const core::FileChange &file)
{
    QMessageBox box(QMessageBox::Question, tr("Restore file?"),
                    tr("Make \"%1\" look exactly like it did in \"%2\"?")
                        .arg(core::PathUtils::displayPath(file.path), m_snapshot.subject),
                    QMessageBox::Cancel, this);
    box.setInformativeText(tr("GitEase saves this as a new snapshot, so nothing in your history is lost. "
                              "Your current version of the file is backed up first."));
    QPushButton *restore = box.addButton(tr("Restore file"), QMessageBox::AcceptRole);
    box.setDefaultButton(restore);
    box.exec();
    if (box.clickedButton() != restore)
        return;
    whenSucceeded(this, m_backend.restoreFileFromSnapshot(m_snapshot, file.path), [] {});
}

QList<TimelineView::RowAction> TimelineView::actionsForRow(int rowIndex)
{
    QList<RowAction> actions;
    const core::TimelineRow *row = m_model->rowAt(rowIndex);
    if (!row)
        return actions;

    if (row->isKept) {
        const core::PutAsideEntry entry = row->kept;
        if (entry.canBringBack()) {
            actions.append({tr("Bring back"), tr("Put these changes back into your project folder. Anything unsaved "
                                                 "right now is kept safe first."),
                            [this, entry] { whenSucceeded(this, m_backend.bringBack(entry), [] {}); }});
        }
        actions.append({tr("Forget…"), tr("Throw this kept work away for good."),
                        [this, entry] { PutAsideView::confirmAndForget(this, m_backend, entry); }});
        return actions;
    }

    const core::Timeline &timeline = m_model->timeline();
    const core::Snapshot snapshot = row->snapshot;
    const core::TimelineLane &lane = timeline.lanes[row->lane];
    const core::RepoStatus &status = m_state.status();
    const QString currentVersion = status.detached ? QString() : status.versionName;

    if (timeline.headRow != rowIndex) {
        actions.append({tr("Go back to this snapshot"),
                        tr("Your files will look exactly like they did here. Nothing newer is lost: one click on "
                           "\"Return to latest\" brings you back."),
                        [this, snapshot] { whenSucceeded(this, m_backend.visitSnapshot(snapshot), [] {}); }});
    }
    actions.append({tr("Start a new version from here…"),
                    tr("Try something different starting from this snapshot. The version you're on stays as it is."),
                    [this, snapshot] {
                        const QString name = VersionNameDialog::ask(this, tr("Start a new version"),
                            tr("A new version starts from \"%1\". The version you're on stays exactly as it is.").arg(snapshot.subject),
                            core::VersionNames::suggestionFromSubject(snapshot.subject), tr("Start version"));
                        if (!name.isEmpty())
                            whenSucceeded(this, m_backend.createVersion(name, snapshot.id), [] {});
                    }});

    if (m_mode == Mode::AllVersions && lane.fromVersion && lane.name != currentVersion) {
        const QString version = lane.name;
        actions.append({tr("Switch to \"%1\"").arg(version),
                        tr("Work on \"%1\" instead. Your unsaved work is kept safe and comes back when you return.").arg(version),
                        [this, version] { switchTo(version); }});
        if (!currentVersion.isEmpty()) {
            actions.append({tr("Bring \"%1\" into \"%2\"…").arg(version, currentVersion),
                            tr("Copy the snapshots of \"%1\" into \"%2\". You'll see what comes in first.").arg(version, currentVersion),
                            [this, version] { bringIn(version); }});
        }
    }
    return actions;
}

void TimelineView::rebuildActionButtons(int row)
{
    // deleteLater: a button may be the one that was just clicked.
    while (QLayoutItem *item = m_actionsLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    const core::TimelineRow *info = m_model->rowAt(row);
    if (!info) {
        m_actions->hide();
        return;
    }
    if (!info->isKept && m_model->timeline().headRow == row) {
        auto *here = new QLabel(tr("✔ Your project folder is at this snapshot right now."), m_actions);
        QFont font = here->font();
        font.setBold(true);
        here->setFont(font);
        m_actionsLayout->addWidget(here);
    }
    for (const RowAction &action : actionsForRow(row)) {
        auto *button = new QPushButton(action.text, m_actions);
        button->setToolTip(action.toolTip);
        connect(button, &QPushButton::clicked, this, action.run);
        m_actionsLayout->addWidget(button);
    }
    m_actionsLayout->addStretch();
    m_actions->show();
}

void TimelineView::showTimelineMenu(const QPoint &position)
{
    const QModelIndex index = m_list->indexAt(position);
    if (index.isValid())
        showRowMenu(index.row(), m_list->viewport()->mapToGlobal(position));
}

void TimelineView::showRowMenu(int row, const QPoint &globalPosition)
{
    const QList<RowAction> actions = actionsForRow(row);
    if (actions.isEmpty())
        return;
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    QList<std::pair<QAction *, std::function<void()>>> runs;
    for (const RowAction &action : actions) {
        QAction *item = menu.addAction(action.text);
        item->setToolTip(action.toolTip);
        runs.append({item, action.run});
    }
    const QAction *chosen = menu.exec(globalPosition);
    for (const auto &[item, run] : std::as_const(runs)) {
        if (item == chosen) {
            run();
            return;
        }
    }
}

} // namespace gitease::ui
