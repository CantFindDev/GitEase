#include "ui/views/PutAsideView.h"
#include "core/i18n/Localization.h"
#include "app/settings/AppSettings.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/KeptWorkText.h"
#include "ui/OperationFeedback.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeView>
#include <QVBoxLayout>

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

PutAsideView::PutAsideView(core::IGitBackend &backend, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_files(new core::FileTreeModel(/*checkable=*/false, this))
    , m_stack(new QStackedWidget(this))
    , m_list(new QListWidget(this))
    , m_emptyState(new QLabel(core::L(QStringLiteral("putAside.nothingPutAsideWheneverGiteaseKeeps")),
                              this))
    , m_title(new QLabel(this))
    , m_details(new QLabel(this))
    , m_bringBack(new QPushButton(themeIcon(QStringLiteral("bring-back")),
                                  core::L(QStringLiteral("putAside.bringBack")), this))
    , m_forget(new QPushButton(themeIcon(QStringLiteral("discard")),
                               core::L(QStringLiteral("putAside.forgetMore")), this))
    , m_fileTree(new QTreeView(this))
    , m_preview(new DiffView(&settings, this))
{
    m_list->setAlternatingRowColors(false);
    connect(m_list, &QListWidget::currentRowChanged, this, &PutAsideView::showEntry);

    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setWordWrap(true);
    m_emptyState->setForegroundRole(QPalette::PlaceholderText);

    QFont titleFont = themeFont(QStringLiteral("lg"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setWordWrap(true);
    m_details->setWordWrap(true);
    m_details->setForegroundRole(QPalette::PlaceholderText);

    m_bringBack->setToolTip(core::L(QStringLiteral("putAside.putTheseFilesBackIntoProject")));
    connect(m_bringBack, &QPushButton::clicked, this, [this] {
        whenSucceeded(this, m_backend.bringBack(m_current), [] {});
    });
    connect(m_forget, &QPushButton::clicked, this, [this] { confirmAndForget(this, m_backend, m_current); });
    setAdvancedMode(m_settings.advancedMode());

    m_fileTree->setModel(m_files);
    m_fileTree->setItemDelegate(new FileTreeDelegate(m_fileTree));
    m_fileTree->setHeaderHidden(true);
    m_fileTree->setUniformRowHeights(true);
    connect(m_fileTree->selectionModel(), &QItemSelectionModel::currentChanged, this, &PutAsideView::showFilePreview);
    connect(m_files, &QAbstractItemModel::modelReset, m_fileTree, &QTreeView::expandAll);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_bringBack);
    buttons->addWidget(m_forget);
    buttons->addStretch();

    auto *details = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->addWidget(m_title);
    detailsLayout->addWidget(m_details);
    detailsLayout->addLayout(buttons);
    detailsLayout->addWidget(m_fileTree, 1);

    auto *right = new QSplitter(Qt::Vertical, this);
    right->addWidget(details);
    right->addWidget(m_preview);
    right->setStretchFactor(0, 2);
    right->setStretchFactor(1, 3);
    right->setChildrenCollapsible(false);

    auto *content = new QSplitter(Qt::Horizontal, this);
    content->addWidget(m_list);
    content->addWidget(right);
    content->setStretchFactor(0, 2);
    content->setStretchFactor(1, 3);
    content->setChildrenCollapsible(false);

    m_stack->addWidget(content);
    m_stack->addWidget(m_emptyState);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_stack);

    connect(&m_state, &core::RepositoryState::putAsideChanged, this, &PutAsideView::rebuildList);
    connect(&m_state, &core::RepositoryState::opened, this, &PutAsideView::rebuildList);
    rebuildList();
}

void PutAsideView::selectEntry(const QString &ref)
{
    for (int row = 0; row < m_entries.size(); ++row) {
        if (m_entries[row].ref == ref) {
            m_list->setCurrentRow(row);
            return;
        }
    }
}

void PutAsideView::confirmAndForget(QWidget *parent, core::IGitBackend &backend, const core::PutAsideEntry &entry)
{
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("putAside.forgetQuestion")),
                    core::L(QStringLiteral("putAside.forgetTitleFilesCantBroughtBack"), {{QStringLiteral("title"), KeptWorkText::title(entry)}}),
                    QMessageBox::Cancel, parent);
    QPushButton *forget = box.addButton(core::L(QStringLiteral("putAside.forget")), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == forget)
        whenSucceeded(parent, backend.forgetPutAside(entry), [] {});
}

void PutAsideView::rebuildList()
{
    const QString selected = m_current.ref;
    m_entries = m_state.putAside();
    m_list->clear();
    const QDateTime now = QDateTime::currentDateTime();
    for (const core::PutAsideEntry &entry : std::as_const(m_entries)) {
        auto *item = new QListWidgetItem(QStringLiteral("● %1\n%2 · %3").arg(KeptWorkText::title(entry), KeptWorkText::reason(entry),
                                                                            TimelineDelegate::friendlyTime(entry.when, now)),
                                         m_list);
        item->setForeground(entry.kind == core::PutAsideEntry::Kind::PutAside
                                ? themeColor(QStringLiteral("color.keptWork"))
                                : m_list->palette().color(QPalette::Text));
    }
    m_stack->setCurrentIndex(m_entries.isEmpty() ? 1 : 0);
    if (m_entries.isEmpty()) {
        m_current = {};
        return;
    }
    int row = 0;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].ref == selected)
            row = i;
    }
    m_list->setCurrentRow(row);
}

void PutAsideView::setAdvancedMode(bool advanced)
{
    // Bringing work back is always there. Throwing it away is the one action here that loses
    // something for good, so it appears only when the person has asked for such actions (docs/01).
    Q_UNUSED(advanced);
    m_forget->setVisible(m_settings.destructiveActionsEnabled());
}

void PutAsideView::showEntry(int row)
{
    if (row < 0 || row >= m_entries.size())
        return;
    const bool sameEntry = m_entries[row].ref == m_current.ref && !m_files->files().isEmpty();
    m_current = m_entries[row];
    m_title->setText(KeptWorkText::title(m_current));
    m_details->setText(QStringLiteral("%1 · %2").arg(KeptWorkText::reason(m_current),
                                                     QLocale().toString(m_current.when, QLocale::LongFormat)));
    m_bringBack->setEnabled(m_current.canBringBack());
    if (sameEntry)
        return;

    const int request = ++m_request;
    m_files->setFiles({});
    m_preview->showLoading();
    QPointer<PutAsideView> self(this);
    onFinished(this, m_backend.loadPutAsideFiles(m_current, [self, request](const QList<core::FileChange> &files) {
        if (!self || request != self->m_request)
            return;
        self->m_files->setFiles(files);
        const QModelIndex first = firstFile(*self->m_files);
        if (first.isValid())
            self->m_fileTree->selectionModel()->setCurrentIndex(first, QItemSelectionModel::ClearAndSelect);
        else
            self->m_preview->showMessage(core::L(QStringLiteral("putAside.noFilesHere")));
    }), {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title(), error.message());
    });
}

void PutAsideView::showFilePreview(const QModelIndex &index)
{
    const core::FileChange *file = m_files->fileAt(index);
    if (!file)
        return;
    const int request = ++m_request;
    m_preview->showLoading();
    QPointer<PutAsideView> self(this);
    onFinished(this, m_backend.loadPutAsideDiff(m_current, *file, [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_request)
            self->m_preview->showDiff(diff);
    }, this), {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title(), error.message());
    });
}

} // namespace gitease::ui
