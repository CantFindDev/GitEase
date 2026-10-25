#include "ui/shell/Shortcuts.h"
#include "platform/IPlatform.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/components/RegionSplit.h"
#include "ui/components/Skeleton.h"
#include "ui/dialogs/BringBackDialog.h"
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
#include "ui/widgets/FileTableHeader.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/tutorial/TourAnchor.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QLocale>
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

constexpr int kSubtitleRole = Qt::UserRole;
constexpr int kIsBackupRole = Qt::UserRole + 1;
/// At most this many cards show at once; more scroll.
constexpr int kVisibleCards = 4;

/// Paints each kept entry as a card: a coloured edge, its icon, its name, and why and when it was kept.
class KeptCardDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static int cardHeight()
    {
        QFont title = themeFont(QStringLiteral("md"));
        title.setBold(true);
        return QFontMetrics(title).height() + QFontMetrics(themeFont(QStringLiteral("sm"))).height()
               + 2 * themeSpace(QStringLiteral("sm")) + 2 * gap();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {option.rect.width(), cardHeight()};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Theme &theme = Theme::instance();
        const QRect card = option.rect.adjusted(0, gap(), -themeSpace(QStringLiteral("xs")), -gap());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        CardStyle look;
        look.fillToken = QStringLiteral("color.bg.panel");
        look.radiusToken = QStringLiteral("sm");
        look.selected = option.state.testFlag(QStyle::State_Selected);
        look.hovered = option.state.testFlag(QStyle::State_MouseOver);
        paintCard(*painter, card, look);
        const bool backup = index.data(kIsBackupRole).toBool();
        const QString tone = backup ? QStringLiteral("color.text.muted") : QStringLiteral("color.keptWork");
        const int edge = theme.size(QStringLiteral("note.accent"), 3);
        painter->setPen(Qt::NoPen);
        painter->setBrush(themeColor(tone));
        painter->drawRoundedRect(QRectF(card.left(), card.top(), edge, card.height()), edge / 2.0, edge / 2.0);
        if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
            paintFocusRing(*painter, card, theme.radius(QStringLiteral("sm")));

        const int pad = themeSpace(QStringLiteral("sm"));
        const int icon = theme.size(QStringLiteral("icon.md"), 16);
        const QRect inner = card.adjusted(edge + pad, pad, -pad, -pad);
        painter->drawPixmap(QRect(inner.left(), inner.top() + (inner.height() - icon) / 2, icon, icon),
                            themeIconPixmap(backup ? QStringLiteral("restore") : QStringLiteral("put-aside"), icon, tone));
        const QRect text = inner.adjusted(icon + pad, 0, 0, 0);
        QFont titleFont = themeFont(QStringLiteral("md"));
        titleFont.setBold(true);
        const QFont small = themeFont(QStringLiteral("sm"));
        const int titleHeight = QFontMetrics(titleFont).height();
        painter->setFont(titleFont);
        painter->setPen(themeColor(backup ? QStringLiteral("color.text.primary") : QStringLiteral("color.keptWork")));
        painter->drawText(QRect(text.left(), text.top(), text.width(), titleHeight), Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(titleFont).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, text.width()));
        painter->setFont(small);
        painter->setPen(themeColor(QStringLiteral("color.text.muted")));
        painter->drawText(QRect(text.left(), text.top() + titleHeight, text.width(), text.height() - titleHeight),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(small).elidedText(index.data(kSubtitleRole).toString(), Qt::ElideRight, text.width()));
        painter->restore();
    }

private:
    static int gap() { return Theme::instance().size(QStringLiteral("rowGap"), 2); }
};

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

PutAsideView::PutAsideView(core::IGitBackend &backend, const platform::IPlatform &platform, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_backend(backend)
    , m_platform(platform)
    , m_state(*backend.state())
    , m_files(new core::FileTreeModel(/*checkable=*/true, this))
    , m_stack(new QStackedWidget(this))
    , m_list(new QListWidget(this))
    , m_emptyState(new EmptyState(MascotFace::Calm, core::L(QStringLiteral("putAside.emptyTitle")),
                                  core::L(QStringLiteral("putAside.emptyBody")), this))
    , m_title(new QLabel(this))
    , m_details(new QLabel(this))
    , m_usage(new QLabel(this))
    , m_forgetAll(new PillButton(core::L(QStringLiteral("putAside.forgetAllMore")), PillButton::Variant::Danger, this))
    , m_bringBack(new PillButton(core::L(QStringLiteral("bringBack.all")), PillButton::Variant::Primary, this))
    , m_bringBackSelected(new PillButton(QString(), PillButton::Variant::Secondary, this))
    , m_forget(new PillButton(core::L(QStringLiteral("putAside.forgetMore")), PillButton::Variant::Danger, this))
    , m_fileTree(new QTreeView(this))
    , m_filesSkeleton(new Skeleton(Skeleton::Shape::FileRows, this, m_fileTree))
    , m_preview(new DiffView(&settings, this))
{
    m_preview->setNotesSource(&m_state);
    m_preview->setNotesScope([](const QString &) { return QList<core::Note>(); });
    m_list->setAlternatingRowColors(false);
    m_list->setItemDelegate(new KeptCardDelegate(m_list));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setMouseTracking(true);
    m_list->setAttribute(Qt::WA_Hover);
    m_list->viewport()->setAutoFillBackground(false);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setAccessibleName(core::L(QStringLiteral("putAside.heading")));
    connect(m_list, &QListWidget::currentRowChanged, this, &PutAsideView::showEntry);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this, &PutAsideView::showEntryMenu);
    static_cast<PillButton *>(m_bringBack)->setIconName(QStringLiteral("bring-back"));
    markTourAnchor(m_bringBack, QStringLiteral("putAside.bringBack"));
    static_cast<PillButton *>(m_bringBackSelected)->setIconName(QStringLiteral("bring-back"));
    static_cast<PillButton *>(m_forget)->setIconName(QStringLiteral("discard"));

    QFont headingFont = themeFont(QStringLiteral("title"));
    headingFont.setBold(true);
    m_title->setFont(headingFont);
    m_title->setText(core::L(QStringLiteral("putAside.heading")));
    m_details->setForegroundRole(QPalette::PlaceholderText);
    m_usage->setForegroundRole(QPalette::PlaceholderText);
    m_usage->setVisible(false);
    static_cast<PillButton *>(m_forgetAll)->setIconName(QStringLiteral("discard"));
    connect(m_forgetAll, &QPushButton::clicked, this, &PutAsideView::confirmAndForgetAll);

    m_bringBack->setToolTip(Shortcuts::tip(core::L(QStringLiteral("bringBack.allTip")), QStringLiteral("bringBack")));
    Shortcuts::add(this, QStringLiteral("bringBack"), Qt::WidgetWithChildrenShortcut, [this] {
        QPushButton *target = m_bringBackSelected->isVisible() && m_bringBackSelected->isEnabled() ? m_bringBackSelected : m_bringBack;
        if (target->isVisible() && target->isEnabled())
            target->click();
    });
    connect(m_bringBack, &QPushButton::clicked, this, [this] {
        BringBackDialog::bringBack(this, m_backend, m_current, {}, m_undo);
    });
    m_bringBackSelected->setToolTip(Shortcuts::tip(core::L(QStringLiteral("bringBack.selectedTip")), QStringLiteral("bringBack")));
    connect(m_bringBackSelected, &QPushButton::clicked, this, [this] {
        QStringList paths;
        for (const core::FileChange &file : m_files->checkedFiles())
            paths.append(file.path);
        BringBackDialog::bringBack(this, m_backend, m_current, paths, m_undo);
    });
    connect(m_files, &core::FileTreeModel::checkedCountChanged, this, &PutAsideView::updateBringBackButtons);
    connect(m_forget, &QPushButton::clicked, this, [this] { confirmAndForget(this, m_backend, m_current); });
    setAdvancedMode(m_settings.advancedMode());

    m_fileTree->setModel(m_files);
    Shortcuts::add(m_fileTree, QStringLiteral("keptTick"), Qt::WidgetShortcut, [this] {
        const QModelIndex current = m_fileTree->currentIndex();
        if (!current.isValid() || !(m_files->flags(current) & Qt::ItemIsUserCheckable))
            return;
        const bool ticked = current.data(Qt::CheckStateRole).toInt() == Qt::Checked;
        m_files->setData(current, ticked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
    });
    m_preview->setProjectFolder([this] { return m_backend.state() ? m_backend.state()->root() : QString(); });
    m_preview->setFmodLoader([this](const QString &folder, std::function<void(const core::FmodFiles &)> done) {
        onFinished(this, m_backend.loadPutAsideFmodChanges(folder, m_current, std::move(done)), {}, {});
    });
    m_fileTree->setItemDelegate(new FileTreeDelegate(m_fileTree));
    m_fileTree->setHeaderHidden(true);
    m_fileTree->setUniformRowHeights(true);
    connect(m_fileTree->selectionModel(), &QItemSelectionModel::currentChanged, this, &PutAsideView::showFilePreview);
    m_fileTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_fileTree, &QWidget::customContextMenuRequested, this, &PutAsideView::showFileMenu);
    connect(m_preview, &DiffView::closeRequested, m_fileTree->selectionModel(), &QItemSelectionModel::clear);
    connect(m_files, &QAbstractItemModel::modelReset, m_fileTree, &QTreeView::expandAll);

    // Top to bottom: what is kept, as cards; the chosen entry's name and actions; its files beside
    // the Content Viewer, which moves like on every other screen.
    auto *headingRow = new QHBoxLayout;
    headingRow->setSpacing(themeSpace(QStringLiteral("sm")));
    headingRow->addWidget(m_title);
    headingRow->addWidget(m_details, 0, Qt::AlignBaseline);
    headingRow->addWidget(m_usage, 0, Qt::AlignBaseline);
    headingRow->addStretch();
    headingRow->addWidget(m_forgetAll);

    m_entryHeader = new PaneHeader(QStringLiteral("put-aside"), QString(), this);
    m_entryHeader->addAction(m_bringBackSelected);
    m_entryHeader->addAction(m_forget);
    m_entryHeader->addAction(m_bringBack);

    auto *files = new QWidget(this);
    auto *filesLayout = new QVBoxLayout(files);
    filesLayout->setContentsMargins(0, 0, 0, 0);
    filesLayout->addWidget(FileTableHeader::withHeader(m_fileTree, *m_files, files), 1);
    files->setMinimumWidth(Theme::instance().size(QStringLiteral("pane.inspectorMin"), 300));
    auto *content = new RegionSplit(QStringLiteral("putAside"), files, m_preview, core::L(QStringLiteral("layout.viewerName")),
                                    m_settings, this);
    content->watchList(m_fileTree);
    connect(m_preview, &DiffView::closeRequested, content, &RegionSplit::dismiss);

    auto *page = new QWidget(this);
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    pageLayout->addLayout(headingRow);
    pageLayout->addWidget(m_list);
    pageLayout->addSpacing(themeSpace(QStringLiteral("sm")));
    pageLayout->addWidget(m_entryHeader);
    pageLayout->addWidget(content, 1);

    m_stack->addWidget(page);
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
        auto *item = new QListWidgetItem(KeptWorkText::title(entry), m_list);
        const QString subtitle = KeptWorkText::reason(entry) + QStringLiteral(" · ") + TimelineDelegate::friendlyTime(entry.when, now);
        item->setData(kSubtitleRole, subtitle);
        item->setData(kIsBackupRole, entry.kind == core::PutAsideEntry::Kind::Backup);
        item->setToolTip(subtitle);
    }
    m_details->setText(core::Ln(QStringLiteral("putAside.count"), int(m_entries.size())));
    refreshUsage();
    const int shown = std::clamp(int(m_entries.size()), 1, kVisibleCards);
    m_list->setFixedHeight(shown * KeptCardDelegate::cardHeight() + 2 * m_list->frameWidth());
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
    m_forgetAll->setVisible(m_settings.destructiveActionsEnabled() && m_backupUsage.count > 0);
}

void PutAsideView::refreshUsage()
{
    const int request = ++m_usageRequest;
    const bool anyBackup = std::any_of(m_entries.cbegin(), m_entries.cend(), [](const core::PutAsideEntry &entry) {
        return entry.kind == core::PutAsideEntry::Kind::Backup;
    });
    if (!anyBackup) {
        m_backupUsage = {};
        m_usage->setVisible(false);
        setAdvancedMode(m_settings.advancedMode());
        return;
    }
    QPointer<PutAsideView> self(this);
    m_backend.loadBackupUsage([self, request](const core::BackupUsage &usage) {
        if (!self || request != self->m_usageRequest)
            return;
        self->m_backupUsage = usage;
        const QString size = QLocale().formattedDataSize(usage.bytes, 1, QLocale::DataSizeTraditionalFormat);
        self->m_usage->setText(QStringLiteral("· ") + core::Ln(QStringLiteral("putAside.usage"), usage.count, {{QStringLiteral("size"), size}}));
        self->m_usage->setVisible(usage.count > 0);
        self->setAdvancedMode(self->m_settings.advancedMode());
    });
}

void PutAsideView::showEntryMenu(const QPoint &position)
{
    const int row = m_list->indexAt(position).row();
    if (row < 0)
        return;
    m_list->setCurrentRow(row);
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    QAction *bringBack = menu.addAction(themeIcon(QStringLiteral("bring-back")), m_bringBack->text());
    bringBack->setToolTip(core::L(QStringLiteral("bringBack.allTip")));
    bringBack->setEnabled(m_bringBack->isEnabled());
    connect(bringBack, &QAction::triggered, m_bringBack, &QPushButton::click);
    if (m_forget->isVisible()) {
        menu.addSeparator();
        QAction *forget = menu.addAction(themeIcon(QStringLiteral("discard")), m_forget->text());
        connect(forget, &QAction::triggered, m_forget, &QPushButton::click);
    }
    menu.exec(m_list->viewport()->mapToGlobal(position));
}

void PutAsideView::showFileMenu(const QPoint &position)
{
    const core::FileChange *file = m_files->fileAt(m_fileTree->indexAt(position));
    if (!file)
        return;
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    const QString path = file->path;
    QAction *one = menu.addAction(themeIcon(QStringLiteral("bring-back")), core::L(QStringLiteral("bringBack.thisFile")));
    one->setEnabled(m_bringBack->isEnabled());
    connect(one, &QAction::triggered, this, [this, path] { BringBackDialog::bringBack(this, m_backend, m_current, {path}, m_undo); });
    QAction *all = menu.addAction(m_bringBack->text());
    all->setEnabled(m_bringBack->isEnabled());
    connect(all, &QAction::triggered, m_bringBack, &QPushButton::click);
    menu.exec(m_fileTree->viewport()->mapToGlobal(position));
}

void PutAsideView::confirmAndForgetAll()
{
    const QString size = QLocale().formattedDataSize(m_backupUsage.bytes, 1, QLocale::DataSizeTraditionalFormat);
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("putAside.forgetAllQuestion")),
                    core::Ln(QStringLiteral("putAside.forgetAllBody"), m_backupUsage.count, {{QStringLiteral("size"), size}}),
                    QMessageBox::Cancel, this);
    QPushButton *forget = box.addButton(core::L(QStringLiteral("putAside.forgetAll")), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == forget)
        whenSucceeded(this, m_backend.forgetAllBackups(), [] {});
}

void PutAsideView::showEntry(int row)
{
    if (row < 0 || row >= m_entries.size())
        return;
    const bool sameEntry = m_entries[row].ref == m_current.ref && m_entries[row].id == m_current.id && !m_files->files().isEmpty();
    m_current = m_entries[row];
    m_entryHeader->setTitle(KeptWorkText::title(m_current));
    m_entryHeader->setSubtitle(KeptWorkText::reason(m_current) + QStringLiteral(" · ")
                               + QLocale().toString(m_current.when, QLocale::LongFormat));
    m_entryHeader->setIconName(m_current.kind == core::PutAsideEntry::Kind::Backup ? QStringLiteral("restore") : QStringLiteral("put-aside"),
                               m_current.kind == core::PutAsideEntry::Kind::Backup ? QStringLiteral("color.text.muted") : QStringLiteral("color.keptWork"));
    m_bringBack->setEnabled(m_current.canBringBack());
    if (sameEntry)
        return;

    const int request = ++m_request;
    m_files->setFiles({});
    m_files->setCheckable(m_current.canBringBack());
    updateBringBackButtons();
    m_filesSkeleton->start(core::L(QStringLiteral("history.loadingFiles")));
    m_preview->showLoading();
    QPointer<PutAsideView> self(this);
    onFinished(this, m_backend.loadPutAsideFiles(m_current, [self, request](const QList<core::FileChange> &files) {
        if (!self || request != self->m_request)
            return;
        self->m_filesSkeleton->stop();
        self->m_files->setFiles(files);
        const QModelIndex first = firstFile(*self->m_files);
        if (first.isValid())
            self->m_fileTree->selectionModel()->setCurrentIndex(first, QItemSelectionModel::ClearAndSelect);
        else
            self->m_preview->showMessage(core::L(QStringLiteral("putAside.noFilesHere")));
    }), {}, [this, request](const core::UserFacingError &error) {
        if (request == m_request)
            m_filesSkeleton->stop();
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title(), error.message());
    });
}

void PutAsideView::updateBringBackButtons()
{
    const int ticked = m_files->checkedCount();
    const bool some = m_current.canBringBack() && ticked > 0 && ticked < m_files->files().size();
    m_bringBackSelected->setVisible(some);
    if (some)
        m_bringBackSelected->setText(core::Ln(QStringLiteral("bringBack.selected"), ticked));
}

void PutAsideView::showFilePreview(const QModelIndex &index)
{
    const core::FileChange *file = m_files->fileAt(index);
    if (!file && index.data(core::FileTreeModel::FmodProjectRole).toBool()) {
        const QString folder = index.data(core::FileTreeModel::PathRole).toString();
        const int request = ++m_request;
        m_preview->showFmodProject(folder);
        QPointer<PutAsideView> self(this);
        onFinished(this, m_backend.loadPutAsideFmodChanges(folder, m_current, [self, request](const core::FmodFiles &files) {
            if (self && request == self->m_request)
                self->m_preview->showFmodChanges(files, {}, &self->m_backend);
        }, this), {}, [this, request](const core::UserFacingError &error) {
            if (error.isError() && request == m_request)
                m_preview->showMessage(error.title(), error.message());
        });
        return;
    }
    if (!file)
        return;
    const int request = ++m_request;
    m_preview->setPath(file->path);
    m_preview->showLoading();
    QPointer<PutAsideView> self(this);
    onFinished(this, m_backend.loadPutAsideDiff(m_current, *file, [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_request)
            self->m_preview->showDiff(diff);
    }, this), {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showFailed(error.title(), error.message(), error.code);
    });
}

} // namespace gitease::ui
