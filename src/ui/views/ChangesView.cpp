#include "ui/views/ChangesView.h"

#include "core/fs/PathUtils.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/IdentityDialog.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/SnapshotComposer.h"

#include <QCheckBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace gitease::ui {
namespace {

// Translucent amber reads well on both light and dark backgrounds.
const QString kWarningStyle = QStringLiteral(
    "background: rgba(208,138,16,0.18); border: 1px solid rgba(208,138,16,0.6); border-radius: 6px;");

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

ChangesView::ChangesView(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_platform(platform)
    , m_state(*backend.state())
    , m_model(*backend.state()->changedFiles())
    , m_collisionWarning(new QLabel(this))
    , m_renameBanner(new QWidget(this))
    , m_renameText(new QLabel(m_renameBanner))
    , m_selectAll(new QCheckBox(tr("Changed files"), this))
    , m_files(new QTreeView(this))
    , m_emptyState(new QLabel(tr("Nothing has changed since your last snapshot."), this))
    , m_composer(new SnapshotComposer(this))
    , m_preview(new DiffView(this))
{
    // ---- Warnings ----
    m_collisionWarning->setStyleSheet(QStringLiteral("QLabel { %1 padding: 8px; }").arg(kWarningStyle));
    m_collisionWarning->setWordWrap(true);
    m_collisionWarning->hide();

    m_renameBanner->setObjectName(QStringLiteral("renameBanner"));
    m_renameBanner->setAttribute(Qt::WA_StyledBackground);
    m_renameBanner->setStyleSheet(QStringLiteral("#renameBanner { %1 }").arg(kWarningStyle));
    m_renameText->setWordWrap(true);
    auto *includeRenames = new QPushButton(tr("Include the new names"), m_renameBanner);
    connect(includeRenames, &QPushButton::clicked, this, &ChangesView::includeCaseRenames);
    auto *bannerLayout = new QHBoxLayout(m_renameBanner);
    bannerLayout->setContentsMargins(8, 8, 8, 8);
    bannerLayout->addWidget(m_renameText, 1);
    bannerLayout->addWidget(includeRenames, 0, Qt::AlignVCenter);
    m_renameBanner->hide();

    // ---- Left: changed files + composer ----
    m_selectAll->setToolTip(tr("Tick or untick all files"));
    QFont selectAllFont = m_selectAll->font();
    selectAllFont.setBold(true);
    m_selectAll->setFont(selectAllFont);
    connect(m_selectAll, &QCheckBox::clicked, this, [this] {
        m_model.setAllChecked(m_model.checkedCount() != int(m_model.files().size()));
    });

    m_files->setModel(&m_model);
    m_files->setItemDelegate(new FileTreeDelegate(m_files));
    m_files->setHeaderHidden(true);
    m_files->setUniformRowHeights(true);
    m_files->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_files, &QTreeView::customContextMenuRequested, this, &ChangesView::showContextMenu);
    connect(m_files->selectionModel(), &QItemSelectionModel::currentChanged, this, &ChangesView::onCurrentChanged);
    connect(m_files, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
        m_collapsedFolders.insert(index.data(core::FileTreeModel::PathRole).toString());
    });
    connect(m_files, &QTreeView::expanded, this, [this](const QModelIndex &index) {
        m_collapsedFolders.remove(index.data(core::FileTreeModel::PathRole).toString());
    });

    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setWordWrap(true);
    m_emptyState->setForegroundRole(QPalette::PlaceholderText);

    connect(m_composer, &SnapshotComposer::saveRequested, this, &ChangesView::save);

    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(m_selectAll);
    leftLayout->addWidget(m_files, 1);
    leftLayout->addWidget(m_emptyState, 1);
    leftLayout->addWidget(m_composer);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(left);
    splitter->addWidget(m_preview);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    splitter->setChildrenCollapsible(false);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_collisionWarning);
    layout->addWidget(m_renameBanner);
    layout->addWidget(splitter, 1);

    // ---- State ----
    connect(&m_state, &core::RepositoryState::opened, this, &ChangesView::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &ChangesView::onStatusChanged);
    connect(&m_state, &core::RepositoryState::caseMismatchesChanged, this, &ChangesView::updateWarnings);
    connect(&m_model, &core::FileTreeModel::checkedCountChanged, this, &ChangesView::updateCounts);
    connect(&m_model, &QAbstractItemModel::modelReset, this, &ChangesView::onListRebuilt);
    onOpened();
}

void ChangesView::onOpened()
{
    m_currentPath.clear();
    m_collapsedFolders.clear();
    ++m_previewRequest;
    m_preview->showMessage(tr("Select a file to see what changed"));
    onStatusChanged();
}

void ChangesView::onStatusChanged()
{
    const bool loaded = m_state.hasStatus();
    const bool hasFiles = !m_model.files().isEmpty();
    m_files->setVisible(hasFiles);
    m_emptyState->setVisible(loaded && !hasFiles);
    m_emptyState->setText(loaded ? tr("Nothing has changed since your last snapshot.") : tr("Looking for changes…"));
    m_composer->setVisible(hasFiles);
    updateWarnings();
    updateCounts();

    // The file may have been edited in another program: refresh its preview quietly.
    if (!m_currentPath.isEmpty() && hasFiles)
        loadPreview(false);
}

void ChangesView::updateWarnings()
{
    const QList<QStringList> collisions = m_state.caseCollisions();
    if (collisions.isEmpty()) {
        m_collisionWarning->hide();
    } else {
        QStringList examples;
        for (const QStringList &group : collisions)
            examples.append(group.join(QStringLiteral(" / ")));
        m_collisionWarning->setText(
            tr("Some file names differ only in capital letters: %1. Windows and most Macs treat these as the "
               "same file, which can confuse teammates. Keep just one spelling.")
                .arg(examples.join(QStringLiteral(", "))));
        m_collisionWarning->show();
    }

    const QList<core::CaseMismatch> mismatches = m_state.caseMismatches();
    if (mismatches.isEmpty()) {
        m_renameBanner->hide();
    } else {
        QStringList examples;
        for (const core::CaseMismatch &mismatch : mismatches.mid(0, 3))
            examples.append(QStringLiteral("\"%1\" → \"%2\"").arg(core::PathUtils::displayPath(mismatch.trackedPath),
                                                                 core::PathUtils::displayPath(mismatch.diskPath)));
        if (mismatches.size() > 3)
            examples.append(tr("and %1 more").arg(mismatches.size() - 3));
        m_renameText->setText(tr("You changed only capital letters in some file names (%1). GitEase can include "
                                 "these new names in your next snapshot.")
                                  .arg(examples.join(QStringLiteral(", "))));
        m_renameBanner->show();
    }
}

void ChangesView::updateCounts()
{
    const int total = int(m_model.files().size());
    const int chosen = m_model.checkedCount();
    m_composer->setFileCounts(chosen, total);
    m_selectAll->setText(total == 0 ? tr("Changed files") : tr("Changed files (%1)").arg(total));
    m_selectAll->setEnabled(total > 0 && m_runningActions == 0);
    m_selectAll->setCheckState(chosen == 0 ? Qt::Unchecked : chosen == total ? Qt::Checked : Qt::PartiallyChecked);
}

void ChangesView::onListRebuilt()
{
    // Open every folder except the ones the user closed.
    m_files->expandAll();
    const auto collapse = [this](const QModelIndex &parent, const auto &self) -> void {
        for (int row = 0; row < m_model.rowCount(parent); ++row) {
            const QModelIndex index = m_model.index(row, 0, parent);
            if (!index.data(core::FileTreeModel::IsFolderRole).toBool())
                continue;
            self(index, self);
            if (m_collapsedFolders.contains(index.data(core::FileTreeModel::PathRole).toString()))
                m_files->collapse(index);
        }
    };
    const QSet<QString> remembered = m_collapsedFolders; // collapse() below would re-add them anyway
    collapse(QModelIndex(), collapse);
    m_collapsedFolders = remembered;

    // Select the same file again if it's still changed, otherwise the first file.
    QModelIndex target = m_model.indexForPath(m_currentPath);
    if (!target.isValid())
        target = firstFile(m_model);
    if (target.isValid()) {
        m_files->scrollTo(target);
        m_files->selectionModel()->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
        return;
    }
    m_currentPath.clear();
    ++m_previewRequest;
    m_preview->showMessage(tr("Select a file to see what changed"));
}

void ChangesView::onCurrentChanged(const QModelIndex &current)
{
    if (!current.isValid())
        return; // cleared by a list rebuild; onListRebuilt() decides what to show
    if (current.data(core::FileTreeModel::IsFolderRole).toBool()) {
        m_currentPath.clear();
        ++m_previewRequest;
        const int count = current.data(core::FileTreeModel::FileCountRole).toInt();
        m_preview->showMessage(core::PathUtils::displayPath(current.data(core::FileTreeModel::PathRole).toString()),
                               count == 1 ? tr("1 changed file") : tr("%1 changed files").arg(count));
        return;
    }
    const QString path = current.data(core::FileTreeModel::PathRole).toString();
    const bool changed = path != m_currentPath;
    m_currentPath = path;
    loadPreview(changed);
}

void ChangesView::loadPreview(bool pathChanged)
{
    const auto &files = m_model.files();
    const auto it = std::find_if(files.cbegin(), files.cend(),
                                 [this](const core::FileChange &file) { return file.path == m_currentPath; });
    if (it == files.cend())
        return;

    const int request = ++m_previewRequest;
    if (pathChanged)
        m_preview->showLoading();

    QPointer<ChangesView> self(this);
    core::GitOperation *operation = m_backend.loadDiff(*it, [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_previewRequest)
            self->m_preview->showDiff(diff);
    });
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_previewRequest)
            m_preview->showMessage(error.title, error.message);
    });
}

void ChangesView::save(const QString &message)
{
    const QList<core::FileChange> files = m_model.checkedFiles();
    setActionRunning(true);
    m_composer->setSaving(true);
    onFinished(this, m_backend.saveSnapshot(message, files),
        [this] {
            m_composer->setSaving(false);
            m_composer->clearMessage();
            setActionRunning(false);
        },
        [this, message](const core::UserFacingError &error) {
            m_composer->setSaving(false);
            setActionRunning(false);
            if (error.kind == core::UserFacingError::Kind::IdentityMissing)
                askForIdentityThenSave(message);
            else if (error.isError())
                ErrorDialog::showError(error, this);
        });
}

void ChangesView::askForIdentityThenSave(const QString &message)
{
    auto current = std::make_shared<core::Identity>();
    whenSucceeded(this, m_backend.readIdentity([current](const core::Identity &identity) { *current = identity; }),
                  [this, current, message] {
        IdentityDialog dialog(*current, this);
        if (dialog.exec() != QDialog::Accepted)
            return;
        whenSucceeded(this, m_backend.saveIdentity(dialog.identity(), dialog.forAllProjects()),
                      [this, message] { save(message); });
    });
}

void ChangesView::confirmAndDiscard(const QList<core::FileChange> &files)
{
    if (files.isEmpty())
        return;
    const QString what = files.size() == 1 ? QStringLiteral("\"%1\"").arg(core::PathUtils::displayPath(files.first().path))
                                           : tr("%1 files").arg(files.size());
    QMessageBox box(QMessageBox::Warning, tr("Discard changes?"),
                    tr("Put %1 back the way it was in the last snapshot?").arg(what), QMessageBox::Cancel, this);
    box.setInformativeText(tr("GitEase keeps a safety backup of your current version first, so this can be undone."));
    QPushButton *discard = box.addButton(tr("Discard changes"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != discard)
        return;

    setActionRunning(true);
    onFinished(this, m_backend.discardChanges(files), [this] { setActionRunning(false); },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::includeCaseRenames()
{
    setActionRunning(true);
    onFinished(this, m_backend.includeCaseRenames(m_state.caseMismatches()), [this] { setActionRunning(false); },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::showContextMenu(const QPoint &position)
{
    const QList<core::FileChange> files = selectedFiles();
    if (files.isEmpty())
        return;
    const bool anyConflicted = std::any_of(files.cbegin(), files.cend(), [](const core::FileChange &file) {
        return file.kind == core::ChangeKind::Conflicted;
    });

    QMenu menu(this);
    QAction *discard = menu.addAction(files.size() == 1 ? tr("Discard changes…")
                                                        : tr("Discard changes to %1 files…").arg(files.size()));
    discard->setEnabled(m_runningActions == 0 && !anyConflicted);

    const QModelIndex clicked = m_files->indexAt(position);
    const QString clickedPath = clicked.isValid() ? clicked.data(core::FileTreeModel::PathRole).toString() : QString();
    const QString absolute = core::PathUtils::absolutePath(m_state.root(), clickedPath);
    QAction *reveal = menu.addAction(tr("Show in folder"));
    reveal->setEnabled(clicked.isValid() && QFileInfo::exists(absolute));

    QAction *chosen = menu.exec(m_files->viewport()->mapToGlobal(position));
    if (chosen == discard)
        confirmAndDiscard(files);
    else if (chosen == reveal)
        m_platform.revealInFileManager(absolute);
}

QList<core::FileChange> ChangesView::selectedFiles() const
{
    // Selecting a folder means every file inside it; don't count a file twice.
    QList<core::FileChange> files;
    QSet<QString> seen;
    const QModelIndexList rows = m_files->selectionModel()->selectedRows();
    for (const QModelIndex &index : rows) {
        for (const core::FileChange &file : m_model.filesUnder(index)) {
            if (!seen.contains(file.path)) {
                seen.insert(file.path);
                files.append(file);
            }
        }
    }
    return files;
}

void ChangesView::setActionRunning(bool running)
{
    m_runningActions = std::max(0, m_runningActions + (running ? 1 : -1));
    const bool idle = m_runningActions == 0;
    m_selectAll->setEnabled(idle && !m_model.files().isEmpty());
    m_renameBanner->setEnabled(idle);
    m_composer->setEnabled(idle);
    m_files->setEnabled(idle); // ticks must not change while a snapshot or discard runs
}

} // namespace gitease::ui
