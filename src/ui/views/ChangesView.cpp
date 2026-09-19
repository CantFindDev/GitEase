#include "ui/views/ChangesView.h"

#include "core/fs/PathUtils.h"
#include "core/lfs/BigFiles.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BigFileOfferDialog.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/IdentityDialog.h"
#include "ui/dialogs/MergeEditorDialog.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/SnapshotComposer.h"

#include <QCheckBox>
#include <QDesktopServices>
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
#include <QUrl>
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

ChangesView::ChangesView(core::IGitBackend &backend, const platform::IPlatform &platform, UndoPresenter undo,
                         QWidget *parent)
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
    , m_decisionButtons(new QWidget(this))
    , m_decisionText(new QLabel(m_decisionButtons))
    , m_keepMine(new QPushButton(m_decisionButtons))
    , m_keepTheirs(new QPushButton(m_decisionButtons))
    , m_keepBoth(new QPushButton(tr("Keep all lines from both"), m_decisionButtons))
    , m_combine(new QPushButton(tr("Combine line by line…"), m_decisionButtons))
    , m_keepBothFiles(new QPushButton(tr("Keep both as separate files"), m_decisionButtons))
    , m_reserveBar(new QWidget(this))
    , m_reserveText(new QLabel(m_reserveBar))
    , m_reserveButton(new QPushButton(m_reserveBar))
    , m_preview(new DiffView(this))
    , m_undo(std::move(undo))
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
    connect(m_composer, &SnapshotComposer::putAsideRequested, this, &ChangesView::putAside);

    // ---- Decisions for a file both sides changed ----
    m_decisionText->setWordWrap(true);
    m_keepBoth->setToolTip(tr("Text files only: every changed line from both versions is kept, yours first"));
    m_combine->setToolTip(tr("Text files: pick exactly which lines to keep from each side, and see the result"));
    m_keepBothFiles->setToolTip(tr("Nothing is lost: your version keeps the name, the other one is saved next to it as a copy"));
    QFont combineFont = m_combine->font();
    combineFont.setBold(true);
    m_combine->setFont(combineFont);
    connect(m_combine, &QPushButton::clicked, this, &ChangesView::openMergeEditor);
    connect(m_keepBothFiles, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::BothFiles); });
    auto *openInEditor = new QPushButton(tr("Open in editor"), m_decisionButtons);
    auto *editedByHand = new QPushButton(tr("I fixed it by hand"), m_decisionButtons);
    editedByHand->setToolTip(tr("Use this after editing the file yourself so it contains what you want"));
    connect(m_keepMine, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::Mine); });
    connect(m_keepTheirs, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::Theirs); });
    connect(m_keepBoth, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::Both); });
    connect(editedByHand, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::EditedByHand); });
    connect(openInEditor, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(core::PathUtils::absolutePath(m_state.root(), m_currentPath)));
    });
    auto *decisionLayout = new QVBoxLayout(m_decisionButtons);
    decisionLayout->setContentsMargins(0, 0, 0, 6);
    auto *decisionRow = new QHBoxLayout;
    for (QPushButton *button : {m_keepMine, m_keepTheirs, m_combine})
        decisionRow->addWidget(button);
    decisionRow->addStretch();
    auto *moreRow = new QHBoxLayout;
    auto *more = new QLabel(tr("More ways:"), m_decisionButtons);
    more->setForegroundRole(QPalette::PlaceholderText);
    moreRow->addWidget(more);
    for (QPushButton *button : {m_keepBothFiles, m_keepBoth, openInEditor, editedByHand})
        moreRow->addWidget(button);
    moreRow->addStretch();
    decisionLayout->addWidget(m_decisionText);
    decisionLayout->addLayout(decisionRow);
    decisionLayout->addLayout(moreRow);
    m_decisionButtons->hide();

    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(m_selectAll);
    leftLayout->addWidget(m_files, 1);
    leftLayout->addWidget(m_emptyState, 1);
    leftLayout->addWidget(m_composer);

    // ---- Reserving a file (projects that store big files separately) ----
    // Neutral rather than amber: this is information, not a warning.
    m_reserveBar->setObjectName(QStringLiteral("reserveBar"));
    m_reserveBar->setAttribute(Qt::WA_StyledBackground);
    m_reserveBar->setStyleSheet(QStringLiteral(
        "#reserveBar { background: rgba(125,125,125,0.14); border: 1px solid rgba(125,125,125,0.35); "
        "border-radius: 6px; }"));
    m_reserveText->setWordWrap(true);
    auto *reserveLayout = new QHBoxLayout(m_reserveBar);
    reserveLayout->setContentsMargins(10, 8, 10, 8);
    reserveLayout->addWidget(m_reserveText, 1);
    reserveLayout->addWidget(m_reserveButton);
    connect(m_reserveButton, &QPushButton::clicked, this, &ChangesView::reserveOrGiveBack);
    m_reserveBar->hide();

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    auto *right = new QWidget(this);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->addWidget(m_decisionButtons);
    rightLayout->addWidget(m_reserveBar);
    rightLayout->addWidget(m_preview, 1);

    splitter->addWidget(left);
    splitter->addWidget(right);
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
    connect(&m_state, &core::RepositoryState::locksChanged, this, &ChangesView::updateReserveBar);
    onOpened();
}

void ChangesView::onOpened()
{
    m_currentPath.clear();
    m_collapsedFolders.clear();
    m_largeFiles = {};
    m_setupHead.clear(); // onStatusChanged() reads the new project's setup
    ++m_previewRequest;
    m_preview->showMessage(tr("Select a file to see what changed"));
    onStatusChanged();
}

void ChangesView::onStatusChanged()
{
    const bool loaded = m_state.hasStatus();
    // A new snapshot (saved here or brought in) can change which files are stored separately.
    if (m_state.status().headCommit != m_setupHead) {
        m_setupHead = m_state.status().headCommit;
        loadLargeFileSetup();
    }
    const bool hasFiles = !m_model.files().isEmpty();
    m_files->setVisible(hasFiles);
    m_emptyState->setVisible(loaded && !hasFiles);
    m_emptyState->setText(loaded ? tr("Nothing has changed since your last snapshot.") : tr("Looking for changes…"));
    // While deciding about clashing files, finishing happens from the bar at the top instead.
    m_composer->setVisible(hasFiles && !m_state.status().needsDecisions());
    updateWarnings();
    updateDecisionButtons();
    updateReserveBar(); // the project may have gone online, or the file may be gone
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
    updateDecisionButtons();
    updateReserveBar();
    loadPreview(changed);
}

void ChangesView::loadLargeFileSetup()
{
    if (!m_state.isOpen())
        return;
    QPointer<ChangesView> self(this);
    m_backend.loadLargeFileSetup([self](const core::LargeFileSetup &setup) {
        if (!self)
            return;
        self->m_largeFiles = setup;
        self->updateReserveBar();
    });
}

void ChangesView::updateReserveBar()
{
    // Reserving only means something for the big files the whole team shares through the online
    // copy -- but a file that is already reserved always shows, so it can be given back.
    const core::FileLock *lock = core::lockFor(m_state.locks(), m_currentPath);
    const bool possible = m_state.status().hasOnlineCopy() && !m_currentPath.isEmpty()
        && (lock != nullptr || core::LargeFileTypes::matches(m_currentPath, m_largeFiles.trackedPatterns));
    m_reserveBar->setVisible(possible);
    if (!possible)
        return;

    const QString name = core::PathUtils::displayPath(m_currentPath);
    if (!lock) {
        m_reserveText->setText(tr("Nobody has reserved \"%1\". Reserve it while you work on it and your "
                                  "teammates will be told to leave it alone.").arg(name));
        m_reserveButton->setText(tr("Reserve this file"));
        m_reserveButton->setEnabled(m_runningActions == 0);
        m_reserveButton->show();
    } else if (lock->mine) {
        m_reserveText->setText(tr("You reserved \"%1\". Give it back when you're done so others can work on it.")
                                   .arg(name));
        m_reserveButton->setText(tr("Give it back"));
        m_reserveButton->setEnabled(m_runningActions == 0);
        m_reserveButton->show();
    } else {
        m_reserveText->setText(tr("%1 is working on \"%2\" right now. You can still edit it, but it can't go "
                                  "into a snapshot until they give it back.").arg(lock->owner, name));
        m_reserveButton->hide();
    }
}

void ChangesView::reserveOrGiveBack()
{
    if (m_currentPath.isEmpty())
        return;
    const core::FileLock *lock = core::lockFor(m_state.locks(), m_currentPath);
    const bool giveBack = lock && lock->mine;
    setActionRunning(true);
    const QString path = m_currentPath;
    core::GitOperation *operation = giveBack ? m_backend.unlockFile(path) : m_backend.lockFile(path);
    onFinished(this, operation, [this] { setActionRunning(false); },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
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
    const QString mineLabel = yoursLabel();
    const QString otherLabel = theirsLabel();
    core::GitOperation *operation = m_backend.loadDiff(*it, [self, request, mineLabel, otherLabel](const core::FileDiff &diff) {
        if (!self || request != self->m_previewRequest)
            return;
        core::FileDiff labelled = diff;
        if (!labelled.beforeLabel.isEmpty()) {
            labelled.beforeLabel = mineLabel;
            labelled.afterLabel = otherLabel;
        }
        self->m_preview->showDiff(labelled);
    });
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_previewRequest)
            m_preview->showMessage(error.title(), error.message());
    });
}

void ChangesView::save(const QString &message)
{
    const QList<core::FileChange> files = m_model.checkedFiles();
    // A file too big to store the normal way is refused by the online service later, when the
    // person has long forgotten about it. Say so now, while a tick is all it takes to fix. Setting
    // it up saves its own snapshot and rebuilds the list, which is why the ticks are kept here.
    offerBigFileStorage(files);
    saveFiles(message, files);
}

void ChangesView::saveFiles(const QString &message, const QList<core::FileChange> &files)
{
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
            if (error.kind == core::UserFacingError::Kind::IdentityMissing) {
                askForIdentityThenSave(message);
            } else if (error.kind == core::UserFacingError::Kind::NeedsNewVersion) {
                // Saving while visiting an old snapshot: start a version there first, then save.
                const QString name = VersionNameDialog::ask(this, tr("Start a new version"),
                    tr("You're looking at an old snapshot. Saving here starts a new version, so nothing newer is affected."),
                    QStringLiteral("new-version"), tr("Start version and save"));
                if (!name.isEmpty())
                    whenSucceeded(this, m_backend.createVersion(name), [this, message] { save(message); });
            }
            else if (error.isError()) {
                ErrorDialog::showError(error, this);
            }
        });
}

// Offers to store the big ones among `files` alongside the project, before they go into a snapshot
// the normal way and the online service refuses them later.
void ChangesView::offerBigFileStorage(const QList<core::FileChange> &files)
{
    if (!m_largeFiles.available || !m_state.isOpen())
        return; // without Git LFS there is nothing to offer

    QList<core::OversizeFile> sizes;
    for (const core::FileChange &file : files) {
        if (file.kind == core::ChangeKind::Deleted)
            continue;
        const QFileInfo info(core::PathUtils::absolutePath(m_state.root(), file.path));
        if (info.isFile())
            sizes.append(core::OversizeFile{file.path, info.size()});
    }

    const QList<core::OversizeFile> big = core::BigFiles::tooBigForSnapshot(sizes, m_largeFiles.trackedPatterns);
    const core::BigFileFix fix = core::BigFiles::fixFor(big, m_largeFiles.trackedPatterns);
    if (fix.add.isEmpty())
        return;
    BigFileOfferDialog::offer(m_backend, BigFileOfferDialog::Moment::BeforeSaving, fix, this);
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
    auto backupRef = std::make_shared<QString>();
    const QString undoText = files.size() == 1 ? tr("Discarded changes to \"%1\".").arg(core::PathUtils::displayPath(files.first().path))
                                               : tr("Discarded changes to %1 files.").arg(files.size());
    onFinished(this, m_backend.discardChanges(files, [backupRef](const QString &ref) { *backupRef = ref; }),
               [this, backupRef, undoText] {
                   setActionRunning(false);
                   offerBringBack(undoText, *backupRef);
               },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::putAside()
{
    setActionRunning(true);
    auto ref = std::make_shared<QString>();
    const int count = int(m_model.files().size());
    const QString undoText = count == 1 ? tr("Put 1 changed file aside.") : tr("Put %1 changed files aside.").arg(count);
    onFinished(this, m_backend.putAside([ref](const QString &created) { *ref = created; }),
               [this, ref, undoText] {
                   setActionRunning(false);
                   offerBringBack(undoText, *ref);
               },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::offerBringBack(const QString &message, const QString &ref)
{
    if (!m_undo || ref.isEmpty())
        return;
    m_undo(message, [this, ref] {
        const QList<core::PutAsideEntry> &entries = m_state.putAside();
        const auto entry = std::find_if(entries.cbegin(), entries.cend(),
                                        [&](const core::PutAsideEntry &candidate) { return candidate.ref == ref; });
        if (entry != entries.cend())
            whenSucceeded(this, m_backend.bringBack(*entry), [] {});
    });
}

void ChangesView::updateDecisionButtons()
{
    const core::RepoStatus &status = m_state.status();
    const auto &files = m_model.files();
    const auto current = std::find_if(files.cbegin(), files.cend(),
                                      [this](const core::FileChange &file) { return file.path == m_currentPath; });
    const bool conflicted = current != files.cend() && current->kind == core::ChangeKind::Conflicted;
    m_decisionButtons->setVisible(conflicted);
    if (!conflicted)
        return;

    if (!status.pendingBringBack.isEmpty()) {
        m_decisionText->setText(tr("Your put-aside work and your saved files both changed \"%1\". Which do you want to keep?")
                                    .arg(core::PathUtils::displayPath(m_currentPath)));
        m_keepMine->setText(tr("Keep saved version"));
        m_keepTheirs->setText(tr("Keep put-aside work"));
    } else if (!status.syncVersion.isEmpty()) {
        m_decisionText->setText(tr("You and someone else both changed \"%1\" since you last synced. Which do you want to keep? "
                                   "Keeping one replaces the other person's changes in this file.")
                                    .arg(core::PathUtils::displayPath(m_currentPath)));
        m_keepMine->setText(tr("Keep yours"));
        m_keepTheirs->setText(tr("Keep the online one"));
    } else {
        const QString other = status.bringInVersion.isEmpty() ? tr("the other version")
                                                              : QStringLiteral("\"%1\"").arg(status.bringInVersion);
        m_decisionText->setText(tr("You and %1 both changed \"%2\". Which do you want to keep?")
                                    .arg(other, core::PathUtils::displayPath(m_currentPath)));
        m_keepMine->setText(tr("Keep yours"));
        m_keepTheirs->setText(status.bringInVersion.isEmpty() ? tr("Keep theirs") : tr("Keep %1").arg(other));
    }
}

void ChangesView::decide(core::ConflictChoice choice)
{
    if (m_currentPath.isEmpty())
        return;
    setActionRunning(true);
    onFinished(this, m_backend.resolveConflict(m_currentPath, choice), [this] { setActionRunning(false); },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

QString ChangesView::yoursLabel() const
{
    return m_state.status().pendingBringBack.isEmpty() ? tr("Yours") : tr("Saved version");
}

QString ChangesView::theirsLabel() const
{
    const core::RepoStatus &status = m_state.status();
    if (!status.pendingBringBack.isEmpty())
        return tr("Put-aside work");
    if (!status.syncVersion.isEmpty())
        return tr("Online version");
    return status.bringInVersion.isEmpty() ? tr("Theirs") : QStringLiteral("\"%1\"").arg(status.bringInVersion);
}

void ChangesView::openMergeEditor()
{
    if (m_currentPath.isEmpty())
        return;
    MergeEditorDialog dialog(m_backend, m_currentPath, yoursLabel(), theirsLabel(), this);
    connect(&dialog, &MergeEditorDialog::notText, this, [this] {
        QMessageBox::information(this, tr("This file can't be combined line by line"),
                                 tr("Only text files can be combined line by line. For pictures, documents and other files, "
                                    "keep one version, or choose \"Keep both as separate files\" so nothing is lost."));
    });
    dialog.exec();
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
    m_reserveButton->setEnabled(idle);
}

} // namespace gitease::ui
