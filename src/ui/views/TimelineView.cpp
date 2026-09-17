#include "ui/views/TimelineView.h"

#include "core/fs/PathUtils.h"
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

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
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

} // namespace

TimelineView::TimelineView(core::IGitBackend &backend, const platform::IPlatform &, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_model(new TimelineModel(this))
    , m_files(new core::FileTreeModel(/*checkable=*/false, this))
    , m_allVersions(new QRadioButton(tr("All versions"), this))
    , m_thisVersion(new QRadioButton(tr("Only this version"), this))
    , m_stack(new QStackedWidget(this))
    , m_list(new QListView(m_stack))
    , m_emptyState(new QLabel(m_stack))
    , m_snapshotTitle(new QLabel(this))
    , m_snapshotDetails(new QLabel(this))
    , m_fileTree(new QTreeView(this))
    , m_preview(new DiffView(this))
{
    // ---- Left: what to show + the timeline ----
    m_allVersions->setChecked(true);
    auto *modeGroup = new QButtonGroup(this);
    modeGroup->addButton(m_allVersions);
    modeGroup->addButton(m_thisVersion);
    connect(modeGroup, &QButtonGroup::buttonClicked, this, [this] {
        m_needsReload = true;
        reloadIfNeeded();
    });
    auto *modeBar = new QHBoxLayout;
    modeBar->addWidget(new QLabel(tr("Show:"), this));
    modeBar->addWidget(m_allVersions);
    modeBar->addWidget(m_thisVersion);
    modeBar->addStretch();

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
    m_stack->addWidget(m_list);
    m_stack->addWidget(m_emptyState);

    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addLayout(modeBar);
    leftLayout->addWidget(m_stack, 1);

    // ---- Right: the selected snapshot, its files and a preview ----
    QFont titleFont = m_snapshotTitle->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.1);
    m_snapshotTitle->setFont(titleFont);
    m_snapshotTitle->setWordWrap(true);
    m_snapshotDetails->setWordWrap(true);
    m_snapshotDetails->setForegroundRole(QPalette::PlaceholderText);
    m_snapshotDetails->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_fileTree->setModel(m_files);
    m_fileTree->setItemDelegate(new FileTreeDelegate(m_fileTree));
    m_fileTree->setHeaderHidden(true);
    m_fileTree->setUniformRowHeights(true);
    m_fileTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_fileTree->selectionModel(), &QItemSelectionModel::currentChanged, this, &TimelineView::showFilePreview);
    connect(m_fileTree, &QTreeView::customContextMenuRequested, this, &TimelineView::showFileContextMenu);
    connect(m_files, &QAbstractItemModel::modelReset, m_fileTree, &QTreeView::expandAll);

    auto *details = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->addWidget(m_snapshotTitle);
    detailsLayout->addWidget(m_snapshotDetails);
    detailsLayout->addWidget(m_fileTree, 1);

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

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(splitter);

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
    m_snapshot = {};
    m_selectedFilePath.clear();
    ++m_request;
    m_model->setTimeline({});
    m_files->setFiles({});
    m_snapshotTitle->clear();
    m_snapshotDetails->clear();
    m_preview->showMessage(tr("Select a snapshot to see what it changed"));
    reloadIfNeeded();
}

void TimelineView::onStatusChanged()
{
    // A new snapshot, a merge or a different version all move the current snapshot.
    const QString head = m_state.status().headCommit;
    if (head != m_lastHead) {
        m_lastHead = head;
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
    const auto operation = m_backend.loadTimeline(m_allVersions->isChecked(), [self](const core::Timeline &timeline) {
        if (!self)
            return;
        const QString selected = self->m_snapshot.id;
        self->m_model->setTimeline(timeline);
        if (timeline.isEmpty()) {
            self->m_emptyState->setText(tr("No snapshots yet. Save your first snapshot in the Changes tab."));
            self->m_stack->setCurrentWidget(self->m_emptyState);
            self->m_snapshot = {};
            self->m_files->setFiles({});
            self->m_snapshotTitle->clear();
            self->m_snapshotDetails->clear();
            self->m_preview->showMessage(tr("Nothing to show yet"));
            return;
        }
        self->m_stack->setCurrentWidget(self->m_list);
        // Keep the selection; otherwise start where the project folder is right now.
        int row = self->m_model->rowForSnapshot(selected);
        if (row < 0)
            row = std::max(0, timeline.headRow);
        self->m_list->selectionModel()->setCurrentIndex(self->m_model->index(row), QItemSelectionModel::ClearAndSelect);
        self->m_list->scrollTo(self->m_model->index(row));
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

void TimelineView::showSnapshot(const QModelIndex &index)
{
    const core::TimelineRow *row = m_model->rowAt(index.row());
    if (!row)
        return;
    if (row->isKept) {
        const bool sameEntry = m_showingKept && row->kept.ref == m_kept.ref;
        m_showingKept = true;
        m_kept = row->kept;
        m_snapshot = {};
        m_snapshotTitle->setText(KeptWorkText::title(m_kept));
        m_snapshotDetails->setText(tr("%1 · %2\n\nRight-click it in the timeline to bring it back.")
                                       .arg(KeptWorkText::reason(m_kept), QLocale().toString(m_kept.when, QLocale::LongFormat)));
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
    QString details = tr("%1 · %2").arg(m_snapshot.authorName,
                                       QLocale().toString(m_snapshot.when, QLocale::LongFormat));
    const QString rest = m_snapshot.description.section(QLatin1Char('\n'), 1).trimmed();
    if (!rest.isEmpty())
        details += QStringLiteral("\n\n") + rest;
    m_snapshotDetails->setText(details);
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

void TimelineView::showFileContextMenu(const QPoint &position)
{
    const core::FileChange *file = m_files->fileAt(m_fileTree->indexAt(position));
    if (!file || m_showingKept)
        return;
    QMenu menu(this);
    QAction *restore = menu.addAction(tr("Restore this file to this version…"));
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
    box.setInformativeText(tr("GitEase saves this as a new snapshot, so nothing in your timeline is lost. "
                              "Your current version of the file is backed up first."));
    QPushButton *restore = box.addButton(tr("Restore file"), QMessageBox::AcceptRole);
    box.setDefaultButton(restore);
    box.exec();
    if (box.clickedButton() != restore)
        return;
    whenSucceeded(this, m_backend.restoreFileFromSnapshot(m_snapshot, file.path), [] {});
}

void TimelineView::showTimelineMenu(const QPoint &position)
{
    const QModelIndex index = m_list->indexAt(position);
    const core::TimelineRow *row = m_model->rowAt(index.row());
    if (!row)
        return;
    const core::Timeline &timeline = m_model->timeline();
    QMenu menu(this);

    if (row->isKept) {
        const core::PutAsideEntry entry = row->kept;
        QAction *bringBack = menu.addAction(tr("Bring back"));
        bringBack->setEnabled(entry.canBringBack());
        QAction *forget = menu.addAction(tr("Forget…"));
        const QAction *chosen = menu.exec(m_list->viewport()->mapToGlobal(position));
        if (chosen == bringBack)
            whenSucceeded(this, m_backend.bringBack(entry), [] {});
        else if (chosen == forget)
            PutAsideView::confirmAndForget(this, m_backend, entry);
        return;
    }

    const core::Snapshot snapshot = row->snapshot;
    const core::TimelineLane &lane = timeline.lanes[row->lane];
    const bool isHere = timeline.headRow == index.row();
    const QString currentVersion = m_state.status().detached ? QString() : m_state.status().versionName;

    QAction *visit = menu.addAction(tr("Visit this snapshot"));
    visit->setEnabled(!isHere);
    QAction *newVersion = menu.addAction(tr("Start a new version from here…"));
    QAction *switchTo = nullptr;
    QAction *bringIn = nullptr;
    if (lane.fromVersion && lane.name != currentVersion) {
        menu.addSeparator();
        if (lane.tipRow == index.row())
            switchTo = menu.addAction(tr("Switch to \"%1\"").arg(lane.name));
        if (!currentVersion.isEmpty())
            bringIn = menu.addAction(tr("Bring \"%1\" into \"%2\"…").arg(lane.name, currentVersion));
    }

    const QAction *chosen = menu.exec(m_list->viewport()->mapToGlobal(position));
    if (!chosen)
        return;
    if (chosen == visit) {
        whenSucceeded(this, m_backend.visitSnapshot(snapshot), [] {});
    } else if (chosen == newVersion) {
        const QString name = VersionNameDialog::ask(this, tr("Start a new version"),
            tr("A new version starts from \"%1\". Your current version stays exactly as it is.").arg(snapshot.subject),
            core::VersionNames::suggestionFromSubject(snapshot.subject), tr("Start version"));
        if (!name.isEmpty())
            whenSucceeded(this, m_backend.createVersion(name, snapshot.id), [] {});
    } else if (chosen == switchTo) {
        whenSucceeded(this, m_backend.switchVersion(lane.name), [] {});
    } else if (chosen == bringIn) {
        const QString version = lane.name;
        BringInDialog dialog(m_backend, version, currentVersion, this);
        if (dialog.exec() == QDialog::Accepted)
            whenSucceeded(this, m_backend.bringInVersion(version), [] {});
    }
}

} // namespace gitease::ui