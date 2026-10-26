#include "ui/views/ProjectFilesView.h"
#include "platform/IPlatform.h"
#include "ui/components/KeepSelection.h"
#include "ui/components/FileListControls.h"
#include "ui/components/Skeleton.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/model/FileLock.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/FileMenu.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/RegionSplit.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/dialogs/TextEditorDialog.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/FileTableHeader.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/tutorial/TourAnchor.h"

#include <QDir>
#include <QCheckBox>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace gitease::ui {
namespace {

/// A tree that draws a faint line down each folder's column, so depth reads at a glance the way
/// a file browser's hierarchy does.
class GuidedTree final : public QTreeView {
public:
    using QTreeView::QTreeView;

protected:
    void drawBranches(QPainter *painter, const QRect &rect, const QModelIndex &index) const override
    {
        int depth = 0;
        for (QModelIndex parent = index.parent(); parent.isValid(); parent = parent.parent())
            ++depth;
        if (depth > 0) {
            const int step = indentation();
            painter->save();
            painter->setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
            for (int level = 0; level < depth; ++level) {
                const qreal x = rect.left() + level * step + step / 2.0 + 0.5;
                painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom() + 1));
            }
            painter->restore();
        }
        QTreeView::drawBranches(painter, rect, index);
    }
};

/// A search opens every folder only up to this many matches; past it only the first two levels
/// open, because opening a hundred thousand rows at once stalls the window.
constexpr int kMaxFilesOpenedBySearch = 5000;

/// Reads each file's size in the project folder; runs on a worker thread.
ProjectFilesView::DiskFacts sizesOnDisk(const QString &root, const QStringList &paths)
{
    ProjectFilesView::DiskFacts facts;
    facts.sizes.reserve(paths.size());
    facts.changed.reserve(paths.size());
    for (const QString &path : paths) {
        const QFileInfo info(core::PathUtils::absolutePath(root, path));
        if (info.isFile()) {
            facts.sizes.insert(path, info.size());
            facts.changed.insert(path, info.lastModified());
        }
    }
    return facts;
}

} // namespace

ProjectFilesView::ProjectFilesView(core::IGitBackend &backend, const platform::IPlatform &platform, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_platform(platform)
    , m_state(*backend.state())
    , m_model(new core::FileTreeModel(false, this))
    , m_delegate(nullptr)
    , m_side(new SegmentedToggle(this))
    , m_differences(new Switch(core::L(QStringLiteral("files.differences")), this))
    , m_search(new SearchField(core::L(QStringLiteral("files.search")), this))
    , m_summary(new QLabel(this))
    , m_stack(new QStackedWidget(this))
    , m_tree(new GuidedTree(m_stack))
    , m_empty(new EmptyState(MascotFace::Calm, QString(), QString(), m_stack))
    , m_preview(new DiffView(&settings, this))
    , m_sizeWatcher(new QFutureWatcher<DiskFacts>(this))
{
    markTourAnchor(this, QStringLiteral("files.tree"));
    m_preview->setNotesSource(&m_state);
    connect(&m_state, &core::RepositoryState::fileNotesChanged, this, [this] { m_model->setNoteCounts(m_state.noteCounts()); });
    m_model->setOtherVersionChanges(m_state.otherVersionChanges());
    connect(&m_state, &core::RepositoryState::otherVersionChangesChanged, this,
            [this] { m_model->setOtherVersionChanges(m_state.otherVersionChanges()); });
    m_side->addOption(QStringLiteral("folder"), core::L(QStringLiteral("files.sideLocal")));
    m_side->addOption(QStringLiteral("sync"), core::L(QStringLiteral("files.sideOnline")));
    m_side->setAccessibleName(core::L(QStringLiteral("files.sideName")));
    m_side->setToolTip(core::L(QStringLiteral("files.sideName")));
    connect(m_side, &SegmentedToggle::currentIndexChanged, this, [this] { reload(); });


    m_differences->setToolTip(core::L(QStringLiteral("files.differencesHint")));
    connect(m_differences, &Switch::toggled, this, [this] { reload(); });
    connect(m_search, &SearchField::searchChanged, this, [this](const QString &text) {
        m_model->setFilter(text);
        m_search->setMatchCount(text.isEmpty() ? -1 : m_model->visibleFileCount());
        if (!text.isEmpty() && m_model->visibleFileCount() <= kMaxFilesOpenedBySearch)
            m_tree->expandAll();
        else if (!text.isEmpty())
            m_tree->expandToDepth(1);
        updateSummary();
    });
    m_summary->setFont(themeFont(QStringLiteral("sm")));
    m_summary->setForegroundRole(QPalette::PlaceholderText);

    m_delegate = new FileTreeDelegate(m_tree);
    m_tree->setModel(m_model);
    m_tree->setItemDelegate(m_delegate);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setMouseTracking(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection); // Ctrl (Cmd on macOS) and Shift pick several
    m_tree->setAccessibleName(core::L(QStringLiteral("files.title")));
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this, &ProjectFilesView::showPreview);
    keepSelectionAcrossRebuilds(m_tree, m_model);
    connect(m_delegate, &FileTreeDelegate::reserveRequested, this, &ProjectFilesView::reserveOrGiveBack);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &ProjectFilesView::showContextMenu);
    connect(&m_state, &core::RepositoryState::locksChanged, this, &ProjectFilesView::updateReserving);
    connect(m_sizeWatcher, &QFutureWatcher<DiskFacts>::finished, this, [this] {
        const DiskFacts facts = m_sizeWatcher->result();
        m_diskSizes = facts.sizes;
        m_diskTimes = facts.changed;
        if (m_files.side == core::ProjectSide::ThisComputer) {
            m_model->setSizes(m_diskSizes);
            m_model->setModifiedTimes(m_diskTimes);
        }
    });

    auto *listPage = new QWidget(m_stack);
    auto *listLayout = new QVBoxLayout(listPage);
    listLayout->setContentsMargins(0, 0, 0, 0);
    m_table = FileTableHeader::withHeader(m_tree, *m_model, listPage);
    listLayout->addWidget(m_table, 1);
    m_arrange = new FileListControls(m_tree, m_table, *m_model, settings, this);
    listLayout->addWidget(m_arrange->grid(), 1);
    m_arrange->setListShown(true);
    m_arrange->setRepositoryRoot(m_state.root());
    connect(&m_state, &core::RepositoryState::opened, m_arrange, [this] { m_arrange->setRepositoryRoot(m_state.root()); });
    connect(m_arrange, &FileListControls::contextMenuRequested, this, &ProjectFilesView::showContextMenuIn);
    connect(m_arrange, &FileListControls::arrangementChanged, this, [this] {
        m_tree->expandToDepth(0);
        updateSummary();
    });
    m_listPage = listPage;
    m_skeleton = new Skeleton(Skeleton::Shape::FileRows, this, m_tree);
    m_skeleton->alsoOver(m_arrange->grid());
    m_stack->addWidget(listPage);
    m_stack->addWidget(m_empty);

    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(themeSpace(QStringLiteral("sm")));
    toolbar->addWidget(m_search, 2);
    toolbar->addWidget(m_summary);
    toolbar->addStretch(1);
    m_arrange->addTo(toolbar);
    auto *countRow = new QHBoxLayout;
    countRow->setSpacing(themeSpace(QStringLiteral("sm")));
    countRow->addWidget(m_side);
    countRow->addStretch(1);
    countRow->addWidget(m_differences);
    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    leftLayout->addLayout(toolbar);
    leftLayout->addLayout(countRow);
    leftLayout->addWidget(m_stack, 1);

    auto *right = new QWidget(this);
    right->setObjectName(QStringLiteral("previewPane"));
    right->setAttribute(Qt::WA_StyledBackground);
    right->setStyleSheet(QStringLiteral("#previewPane { background: %1; border: 1px solid %3; border-radius: %2px; }")
                             .arg(themeColor(QStringLiteral("color.bg.raised")).name())
                             .arg(themeRadius(QStringLiteral("md")))
                             .arg(themeColor(QStringLiteral("color.line.subtle")).name()));
    auto *rightLayout = new QVBoxLayout(right);
    const int pane = themeSpace(QStringLiteral("md"));
    rightLayout->setContentsMargins(pane, pane, pane, pane);
    rightLayout->addWidget(m_preview, 1);

    auto *split = new RegionSplit(QStringLiteral("files"), left, right, core::L(QStringLiteral("layout.viewerName")),
                                  settings, this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(split);

    m_preview->showEmpty();
    m_preview->setProjectFolder([this] { return m_backend.state() ? m_backend.state()->root() : QString(); }, &m_platform);
    connect(m_preview, &DiffView::closeRequested, m_tree->selectionModel(), &QItemSelectionModel::clear);
    split->watchList(m_tree);
    split->watchList(m_arrange->grid());
    connect(m_preview, &DiffView::closeRequested, split, &RegionSplit::dismiss);
    m_preview->setEditHandler([this](const QString &absolutePath) {
        if (m_backend.state())
            openInTextEditor(this, m_backend, QDir(m_backend.state()->root()).relativeFilePath(absolutePath));
    });
    connect(&m_state, &core::RepositoryState::opened, this, [this] {
        m_loadedFor.clear();
        if (m_active)
            reload();
    });
    connect(&m_state, &core::RepositoryState::statusChanged, this, [this] {
        if (m_active && stateKey() != m_loadedFor)
            reload();
    });
}

ProjectFilesView::~ProjectFilesView()
{
    m_sizeWatcher->waitForFinished();
}

void ProjectFilesView::setActive(bool active)
{
    m_active = active;
    if (active && stateKey() != m_loadedFor)
        reload();
}

QString ProjectFilesView::stateKey() const
{
    const core::RepoStatus &status = m_state.status();
    return QStringList{status.versionName, status.headCommit, status.upstream, QString::number(status.behindCount),
                       QString::number(status.files.size()), QString::number(m_side->currentIndex()),
                       m_differences->isChecked() ? QStringLiteral("1") : QStringLiteral("0")}
        .join(QLatin1Char('|'));
}

void ProjectFilesView::reload()
{
    if (!m_state.isOpen() || !m_state.hasStatus())
        return;
    if (m_loading) {
        m_reloadAgain = true;
        return;
    }
    m_loading = true;
    if (m_model->files().isEmpty()) {
        m_stack->setCurrentWidget(m_listPage);
        m_skeleton->start(core::L(QStringLiteral("operation.loadingProjectFiles")));
        updateSummary();
    }
    m_loadedFor = stateKey();
    if (m_state.status().headCommit != m_setupHead) {
        m_setupHead = m_state.status().headCommit;
        loadLargeFileSetup();
    }
    const core::ProjectSide side = m_side->currentIndex() == 1 ? core::ProjectSide::Online : core::ProjectSide::ThisComputer;
    const bool differences = m_differences->isChecked();
    auto files = std::make_shared<core::ProjectFiles>();
    auto differing = std::make_shared<QList<core::FileChange>>();
    QPointer<ProjectFilesView> self(this);

    const auto finish = [this, self, files, differing] {
        if (!self)
            return;
        m_loading = false;
        m_skeleton->stop();
        m_files = std::move(*files);
        m_differing = std::move(*differing);
        rebuildList();
        if (m_reloadAgain) {
            m_reloadAgain = false;
            reload();
        }
    };
    const auto failed = [this](const core::UserFacingError &error) {
        m_loading = false;
        m_skeleton->stop();
        m_empty->setFace(MascotFace::Sad);
        m_empty->setText(error.title(), error.message());
        m_stack->setCurrentWidget(m_empty);
    };
    onFinished(this, m_backend.loadProjectFiles(side, [files](const core::ProjectFiles &loaded) { *files = loaded; }),
               [this, self, differences, differing, finish, failed] {
                   if (!self)
                       return;
                   if (!differences) {
                       finish();
                       return;
                   }
                   onFinished(this, m_backend.loadOnlineDifferences([differing](const QList<core::FileChange> &loaded) {
                       *differing = loaded;
                   }), finish, failed);
               },
               failed);
}

void ProjectFilesView::rebuildList()
{
    const bool online = m_files.side == core::ProjectSide::Online;
    m_delegate->setRepositoryRoot(online ? QString() : m_state.root());

    if (!m_files.available) {
        m_empty->setFace(MascotFace::Calm);
        m_empty->setText(core::L(QStringLiteral("files.notOnlineTitle")), core::L(QStringLiteral("files.notOnlineBody")));
        m_stack->setCurrentWidget(m_empty);
        m_model->setFiles({});
        m_differences->setEnabled(false);
        updateSummary();
        return;
    }
    m_differences->setEnabled(!m_state.status().remoteUrl.isEmpty());

    QHash<QString, core::ChangeKind> marks;
    for (const core::FileChange &change : std::as_const(m_differing))
        marks.insert(change.path, change.kind);
    const core::ChangeKind onlyOnOtherSide = online ? core::ChangeKind::New : core::ChangeKind::Deleted;

    QList<core::FileChange> list;
    list.reserve(m_files.files.size() + m_differing.size());
    QSet<QString> unmarked;
    QSet<QString> listed;
    QHash<QString, qint64> sizes;
    for (const core::ProjectFile &file : std::as_const(m_files.files)) {
        const auto mark = marks.constFind(file.path);
        list.append({file.path, {}, mark != marks.constEnd() ? *mark : core::ChangeKind::Modified, '.', '.'});
        if (mark == marks.constEnd())
            unmarked.insert(file.path);
        listed.insert(file.path);
        if (file.size >= 0)
            sizes.insert(file.path, file.size);
    }
    for (const core::FileChange &change : std::as_const(m_differing)) {
        if (change.kind == onlyOnOtherSide && !listed.contains(change.path))
            list.append(change);
    }
    m_model->setFiles(list);
    m_model->setUnmarked(unmarked);
    updateReserving();
    if (online) {
        m_model->setSizes(sizes);
        m_model->setModifiedTimes({});
    } else {
        m_model->setSizes(m_diskSizes);
        m_model->setModifiedTimes(m_diskTimes);
        readSizes();
    }
    m_tree->expandToDepth(0);
    takeWantedPath();
    if (list.isEmpty()) {
        m_empty->setFace(MascotFace::Calm);
        m_empty->setText(core::L(QStringLiteral("files.emptyTitle")), core::L(QStringLiteral("files.emptyBody")));
        m_stack->setCurrentWidget(m_empty);
    } else {
        m_stack->setCurrentWidget(m_listPage);
    }
    updateSummary();
}

void ProjectFilesView::updateReserving()
{
    QHash<QString, QString> owners;
    QSet<QString> mine;
    for (const core::FileLock &lock : m_state.locks()) {
        owners.insert(lock.path, lock.owner);
        if (lock.mine)
            mine.insert(lock.path);
    }
    m_model->setLocks(std::move(owners), std::move(mine));
    QSet<QString> stored;
    for (const core::FileChange &file : m_model->files()) {
        if (core::LargeFileTypes::matches(file.path, m_trackedPatterns))
            stored.insert(file.path);
    }
    m_model->setStoredSeparately(std::move(stored));
    m_model->setReservingOffered(m_files.available && m_state.status().hasOnlineCopy());
}

void ProjectFilesView::loadLargeFileSetup()
{
    QPointer<ProjectFilesView> self(this);
    m_backend.loadLargeFileSetup([self](const core::LargeFileSetup &setup) {
        if (!self)
            return;
        self->m_trackedPatterns = setup.trackedPatterns;
        self->updateReserving();
    });
}

void ProjectFilesView::reserveOrGiveBack(const QString &path)
{
    const core::FileLock *lock = core::lockFor(m_state.locks(), path);
    whenSucceeded(this, lock && lock->mine ? m_backend.unlockFile(path) : m_backend.lockFile(path), [] {});
}

void ProjectFilesView::showContextMenu(const QPoint &position)
{
    showContextMenuIn(m_tree, position);
}

void ProjectFilesView::showContextMenuIn(QAbstractItemView *view, const QPoint &position)
{
    const QModelIndex index = view->indexAt(position);
    if (!index.isValid())
        return;
    const QString path = index.data(core::FileTreeModel::PathRole).toString();
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    if (index.data(core::FileTreeModel::IsFolderRole).toBool()) {
        const QString absolute = core::PathUtils::absolutePath(m_state.root(), path);
        QAction *reveal = menu.addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("changes.showFolder")));
        reveal->setEnabled(QFileInfo::exists(absolute));
        connect(reveal, &QAction::triggered, this, [this, absolute] { m_platform.revealInFileManager(absolute); });
    } else {
        addFileOpenActions(menu, this, m_backend, m_platform, path);
        menu.addSeparator();
        // With several files picked, reserving (or giving back) takes every picked file in the same state.
        const core::FileLock *lock = core::lockFor(m_state.locks(), path);
        const bool givingBack = lock && lock->mine;
        QStringList alike;
        for (const QModelIndex &picked : view->selectionModel()->selectedRows()) {
            const QString other = picked.data(core::FileTreeModel::PathRole).toString();
            if (picked.data(core::FileTreeModel::IsFolderRole).toBool() || !m_model->isReservable(other))
                continue;
            const core::FileLock *otherLock = core::lockFor(m_state.locks(), other);
            if (givingBack ? (otherLock && otherLock->mine) : !otherLock)
                alike.append(other);
        }
        if (!alike.contains(path) || alike.size() < 2) {
            addReserveAction(menu, lock, m_model->isReservable(path), true, [this, path] { reserveOrGiveBack(path); });
        } else {
            QAction *all = menu.addAction(themeIcon(givingBack ? QStringLiteral("unlock") : QStringLiteral("lock")),
                                          core::L(givingBack ? QStringLiteral("changes.giveBackCount") : QStringLiteral("changes.reserveCount"),
                                                  {{QStringLiteral("count"), alike.size()}}));
            connect(all, &QAction::triggered, this, [this, alike] {
                for (const QString &one : alike)
                    reserveOrGiveBack(one);
            });
        }
    }
    menu.exec(view->viewport()->mapToGlobal(position));
}

void ProjectFilesView::reveal(const QString &path)
{
    m_wantedPath = path;
    if (!m_search->text().isEmpty())
        m_search->clear();
    takeWantedPath();
}

bool ProjectFilesView::takeWantedPath()
{
    if (m_wantedPath.isEmpty())
        return false;
    const QModelIndex target = m_model->indexForPath(m_wantedPath);
    if (!target.isValid())
        return false;
    m_wantedPath.clear();
    for (QModelIndex parent = target.parent(); parent.isValid(); parent = parent.parent())
        m_tree->expand(parent);
    m_tree->selectionModel()->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
    m_tree->scrollTo(target);
    return true;
}

void ProjectFilesView::readSizes()
{
    if (m_sizeWatcher->isRunning())
        return;
    QStringList paths;
    paths.reserve(m_files.files.size());
    for (const core::ProjectFile &file : std::as_const(m_files.files))
        paths.append(file.path);
    m_sizeWatcher->setFuture(QtConcurrent::run(sizesOnDisk, m_state.root(), paths));
}

void ProjectFilesView::showPreview(const QModelIndex &index)
{
    const core::FileChange *file = m_model->fileAt(index);
    if (!file) {
        if (!index.isValid()) {
            m_preview->showEmpty();
            return;
        }
        QStringList inside;
        if (m_files.side == core::ProjectSide::ThisComputer) {
            for (const core::FileChange &each : m_model->filesUnder(index))
                inside.append(each.path);
        }
        m_preview->showFolder(index.data(core::FileTreeModel::PathRole).toString(),
                              index.data(core::FileTreeModel::FileCountRole).toInt(), inside, true);
        return;
    }
    const bool marked = index.data(core::FileTreeModel::KindRole).isValid();
    const core::ProjectSide side = m_files.side;
    const bool compare = m_differences->isChecked() && marked;
    m_preview->setPath(file->path);
    m_preview->setFileVersions(side == core::ProjectSide::ThisComputer ? &m_backend : nullptr);
    m_preview->showLoading();
    const int request = ++m_request;
    QPointer<ProjectFilesView> self(this);
    onFinished(this, m_backend.loadProjectFilePreview(*file, side, compare, [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_request)
            self->m_preview->showDiff(diff);
    }, this), [] {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showFailed(error.title(), error.message(), error.code);
    });
}

void ProjectFilesView::updateSummary()
{
    const int count = int(m_model->files().size());
    if (m_loading && count == 0) {
        m_summary->clear();
        return;
    }
    QString text = core::Ln(QStringLiteral("files.count"), count, {{QStringLiteral("count"), QLocale().toString(count)}});
    if (m_differences->isChecked() && m_files.available) {
        const int differing = int(m_differing.size());
        text += QStringLiteral(" · ") + core::Ln(QStringLiteral("files.differ"), differing, {{QStringLiteral("count"), differing}});
    }
    m_summary->setText(text);
}

} // namespace gitease::ui
