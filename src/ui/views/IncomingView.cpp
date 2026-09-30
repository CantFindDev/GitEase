#include "ui/views/IncomingView.h"
#include "core/service/RepositoryState.h"

#include "core/i18n/Localization.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/RegionSplit.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/FileTableHeader.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QTreeView>
#include <QVBoxLayout>

namespace gitease::ui {

IncomingView::IncomingView(core::IGitBackend &backend, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_files(new core::FileTreeModel(false, this))
    , m_title(new QLabel(this))
    , m_meta(new QLabel(this))
    , m_hint(new QLabel(core::L(QStringLiteral("incoming.hint")), this))
    , m_sync(new PillButton(QString(), PillButton::Variant::Primary, this))
    , m_list(new QListWidget(this))
    , m_filesLabel(new QLabel(this))
    , m_tree(new QTreeView(this))
    , m_preview(new DiffView(&settings, this))
{
    QFont titleFont = themeFont(QStringLiteral("title"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setWordWrap(true);
    const QFont small = themeFont(QStringLiteral("sm"));
    for (QLabel *label : {m_meta, m_hint, m_filesLabel}) {
        label->setFont(small);
        label->setForegroundRole(QPalette::PlaceholderText);
        label->setWordWrap(true);
    }
    connect(m_sync, &QPushButton::clicked, this, &IncomingView::syncRequested);

    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setAccessibleName(core::L(QStringLiteral("incoming.listName")));
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const int index = m_list->row(item);
        if (index >= 0 && index < m_snapshots.size())
            emit snapshotChosen(m_snapshots.at(index));
    });

    m_tree->setModel(m_files);
    m_tree->setItemDelegate(new FileTreeDelegate(m_tree));
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    connect(m_files, &QAbstractItemModel::modelReset, m_tree, &QTreeView::expandAll);
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this, &IncomingView::showPreview);

    auto *fixed = new QWidget(this);
    auto *fixedLayout = new QVBoxLayout(fixed);
    fixedLayout->setContentsMargins(0, 0, 0, 0);
    fixedLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *actionRow = new QHBoxLayout;
    actionRow->addWidget(m_sync);
    actionRow->addWidget(m_hint, 1);
    fixedLayout->addWidget(m_title);
    fixedLayout->addWidget(m_meta);
    fixedLayout->addLayout(actionRow);
    fixedLayout->addWidget(m_list);
    fixedLayout->addWidget(m_filesLabel);
    fixedLayout->addWidget(FileTableHeader::withHeader(m_tree, *m_files, fixed), 1);

    auto *regions = new RegionSplit(QStringLiteral("incoming"), fixed, m_preview, core::L(QStringLiteral("layout.viewerName")),
                                    settings, this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
    layout->addWidget(regions);
    m_preview->showEmpty();
    m_preview->setProjectFolder([this] { return m_backend.state() ? m_backend.state()->root() : QString(); });
    connect(m_preview, &DiffView::closeRequested, m_tree->selectionModel(), &QItemSelectionModel::clear);
}

void IncomingView::setSync(const QString &text, const QString &iconName, bool enabled, const QString &toolTip)
{
    m_sync->setText(text);
    m_sync->setIconName(iconName);
    m_sync->setEnabled(enabled);
    m_sync->setToolTip(toolTip);
}

void IncomingView::showRun(const QList<core::Snapshot> &snapshots)
{
    m_snapshots = snapshots;
    m_combined.clear();
    m_order.clear();
    m_files->setFiles({});
    m_list->clear();
    m_preview->showEmpty();
    if (snapshots.isEmpty())
        return;
    const QDateTime now = QDateTime::currentDateTime();
    const core::Snapshot &newest = snapshots.first();
    m_title->setText(core::Ln(QStringLiteral("incoming.title"), int(snapshots.size()),
                              {{QStringLiteral("count"), int(snapshots.size())}, {QStringLiteral("person"), newest.authorName}}));
    m_meta->setText(core::L(QStringLiteral("incoming.meta"), {{QStringLiteral("ago"), TimelineDelegate::friendlyTime(newest.when, now)}}));
    for (const core::Snapshot &snapshot : snapshots) {
        auto *item = new QListWidgetItem(snapshot.subject + QStringLiteral("  ·  ") + TimelineDelegate::friendlyTime(snapshot.when, now), m_list);
        item->setToolTip(core::L(QStringLiteral("incoming.openHint")));
    }
    const int rowHeight = std::max(m_list->sizeHintForRow(0), m_list->fontMetrics().height());
    m_list->setFixedHeight(std::min(int(snapshots.size()), 6) * rowHeight + 2 * m_list->frameWidth() + 4);
    m_filesLabel->setText(core::L(QStringLiteral("incoming.loadingFiles")));
    ++m_request;
    loadFiles(int(m_snapshots.size()) - 1);
}

void IncomingView::loadFiles(int index)
{
    if (index < 0) {
        QList<core::FileChange> files;
        files.reserve(m_order.size());
        for (const QString &path : std::as_const(m_order)) {
            if (m_combined.contains(path))
                files.append(m_combined.value(path));
        }
        m_files->setFiles(files);
        m_filesLabel->setText(core::Ln(QStringLiteral("incoming.fileCount"), int(files.size()), {{QStringLiteral("count"), int(files.size())}}));
        return;
    }
    const int request = m_request;
    QPointer<IncomingView> self(this);
    onFinished(this, m_backend.loadSnapshotFiles(m_snapshots.at(index), [self, request](const QList<core::FileChange> &files) {
        if (!self || request != self->m_request)
            return;
        for (const core::FileChange &file : files) {
            const auto earlier = self->m_combined.constFind(file.path);
            if (earlier == self->m_combined.constEnd()) {
                self->m_combined.insert(file.path, file);
                self->m_order.append(file.path);
                continue;
            }
            if (earlier->kind == core::ChangeKind::New && file.kind == core::ChangeKind::Deleted)
                self->m_combined.remove(file.path);
            else if (earlier->kind != core::ChangeKind::New)
                self->m_combined.insert(file.path, file);
        }
    }), [this, self, request, index] {
        if (self && request == m_request)
            loadFiles(index - 1);
    }, [this, request](const core::UserFacingError &error) {
        if (request == m_request)
            m_filesLabel->setText(error.title());
    });
}

void IncomingView::showPreview(const QModelIndex &index)
{
    const core::FileChange *file = m_files->fileAt(index);
    if (!file || m_snapshots.isEmpty())
        return;
    core::Snapshot range = m_snapshots.first();
    range.parents = m_snapshots.last().parents.isEmpty() ? QStringList() : QStringList{m_snapshots.last().parents.first()};
    m_preview->setPath(file->path);
    m_preview->showLoading();
    const int request = ++m_previewRequest;
    QPointer<IncomingView> self(this);
    onFinished(this, m_backend.loadSnapshotDiff(range, *file, [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_previewRequest)
            self->m_preview->showDiff(diff);
    }, this), [] {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_previewRequest)
            m_preview->showFailed(error.title(), error.message(), error.code);
    });
}

} // namespace gitease::ui
