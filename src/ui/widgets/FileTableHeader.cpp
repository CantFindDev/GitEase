#include "ui/widgets/FileTableHeader.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/FileTreeDelegate.h"

#include <QTimer>
#include <QAbstractButton>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QTransform>
#include <QTreeView>
#include <QVBoxLayout>

namespace gitease::ui {

/// One column's name as a flat button: `sm` muted words, brighter on hover, with a chevron
/// pointing the way the list is sorted while it is the column in use.
class FileTableHeader::Column final : public QAbstractButton {
public:
    Column(const QString &nameKey, Qt::Alignment alignment, QWidget *parent, const QString &iconName = {})
        : QAbstractButton(parent)
        , m_name(core::L(nameKey))
        , m_iconName(iconName)
        , m_alignment(alignment)
    {
        setFont(themeFont(QStringLiteral("sm")));
        setFocusPolicy(Qt::TabFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setToolTip(core::L(QStringLiteral("files.column.sortBy"), {{QStringLiteral("column"), m_name}}));
        setSorted(false, Qt::AscendingOrder);
    }

    /// Whether the list is sorted by this column, and which way; also what a screen reader hears.
    void setSorted(bool sorted, Qt::SortOrder order)
    {
        m_sorted = sorted;
        m_order = order;
        const QString name = !sorted ? core::L(QStringLiteral("files.column.notSorted"), {{QStringLiteral("column"), m_name}})
                             : order == Qt::AscendingOrder
                                 ? core::L(QStringLiteral("files.column.sortedAscending"), {{QStringLiteral("column"), m_name}})
                                 : core::L(QStringLiteral("files.column.sortedDescending"), {{QStringLiteral("column"), m_name}});
        setAccessibleName(name);
        update();
    }

    /// The width the words and the arrow need.
    int naturalWidth() const
    {
        return fittingWidth(font(), m_name) + arrowSize() + iconRoom() + themeSpace(QStringLiteral("xs")) * 3;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor ink = themeColor(m_sorted || underMouse() ? QStringLiteral("color.text.primary")
                                                               : QStringLiteral("color.text.muted"));
        const int gap = themeSpace(QStringLiteral("xs"));
        const int arrow = arrowSize();
        const int icon = iconRoom();
        const int textWidth = std::min(fittingWidth(font(), m_name), width() - arrow - icon - gap * 2);
        const int total = icon + textWidth + gap + arrow;
        int left = m_alignment.testFlag(Qt::AlignRight) ? width() - total - gap : gap;
        if (icon > 0) {
            const int side = arrowSize();
            painter.drawPixmap(QRect(left, (height() - side) / 2, side, side), Icons::instance().pixmap(m_iconName, side, ink));
            left += icon;
        }
        painter.setPen(ink);
        painter.drawText(QRect(left, 0, textWidth, height()), Qt::AlignVCenter | Qt::AlignLeft,
                         fontMetrics().elidedText(m_name, Qt::ElideRight, textWidth));
        if (m_sorted) {
            QPixmap chevron = Icons::instance().pixmap(QStringLiteral("chevron-down"), arrow, ink);
            if (m_order == Qt::AscendingOrder)
                chevron = chevron.transformed(QTransform().rotate(180));
            painter.drawPixmap(QRect(left + textWidth + gap, (height() - arrow) / 2, arrow, arrow), chevron);
        }
        if (hasFocus())
            paintFocusRing(painter, QRectF(rect()).adjusted(1, 1, -1, -1), Theme::instance().radius(QStringLiteral("sm")));
    }

private:
    int arrowSize() const { return Theme::instance().size(QStringLiteral("glyph"), 12); }
    /// The room the column's icon takes before its name, or 0 without one.
    int iconRoom() const { return m_iconName.isEmpty() ? 0 : arrowSize() + themeSpace(QStringLiteral("xs")); }

    QString m_name;
    QString m_iconName;
    Qt::Alignment m_alignment;
    bool m_sorted = false;
    Qt::SortOrder m_order = Qt::AscendingOrder;
};

FileTableHeader::FileTableHeader(QTreeView *view, core::FileTreeModel &model, QWidget *parent)
    : QWidget(parent)
    , m_view(view)
    , m_model(model)
    , m_name(new Column(QStringLiteral("files.column.name"), Qt::AlignLeft, this, QStringLiteral("file-text")))
    , m_size(new Column(QStringLiteral("files.column.size"), Qt::AlignRight, this, QStringLiteral("big-file")))
    , m_reserved(new Column(QStringLiteral("files.column.reserved"), Qt::AlignLeft, this, QStringLiteral("lock")))
    , m_modified(new Column(QStringLiteral("files.column.modified"), Qt::AlignLeft, this, QStringLiteral("history")))
    , m_location(new Column(QStringLiteral("files.column.location"), Qt::AlignLeft, this, QStringLiteral("folder")))
{
    connect(m_modified, &QAbstractButton::clicked, this, [this] { sortBy(core::FileTreeModel::SortKey::Modified); });
    connect(m_location, &QAbstractButton::clicked, this, [this] { sortBy(core::FileTreeModel::SortKey::Location); });
    setAccessibleName(core::L(QStringLiteral("files.column.header")));
    connect(m_name, &QAbstractButton::clicked, this, [this] { sortBy(core::FileTreeModel::SortKey::Name); });
    connect(m_size, &QAbstractButton::clicked, this, [this] { sortBy(core::FileTreeModel::SortKey::Size); });
    connect(m_reserved, &QAbstractButton::clicked, this, [this] { sortBy(core::FileTreeModel::SortKey::Reserved); });

    view->viewport()->installEventFilter(this);
    connect(&model, &QAbstractItemModel::modelReset, this, &FileTableHeader::relayout);
    connect(&model, &QAbstractItemModel::layoutChanged, this, &FileTableHeader::relayout);
    connect(&model, &QAbstractItemModel::dataChanged, this, &FileTableHeader::relayoutSoon);
    relayout();
}

namespace {

/// A file list and its column names in one square-cornered outlined frame: the names on the panel colour with a
/// line under them, the rows on the base colour.
class FramedTable final : public QWidget {
public:
    explicit FramedTable(QWidget *parent)
        : QWidget(parent)
    {
    }

    QWidget *header = nullptr;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath body;
        body.addRect(frame);
        painter.fillPath(body, themeColor(QStringLiteral("color.bg.base")));
        if (header) {
            const qreal bottom = header->geometry().bottom() + 1;
            QPainterPath band;
            band.addRect(QRectF(0, 0, width(), bottom));
            painter.fillPath(body.intersected(band), themeColor(QStringLiteral("color.bg.panel")));
            painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1.0));
            painter.drawLine(QPointF(1, bottom - 0.5), QPointF(width() - 1, bottom - 0.5));
        }
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(body);
    }
};

} // namespace

QWidget *FileTableHeader::withHeader(QTreeView *view, core::FileTreeModel &model, QWidget *parent)
{
    return framed(new FileTableHeader(view, model, parent), view, parent);
}

QWidget *FileTableHeader::framed(FileTableHeader *header, QTreeView *view, QWidget *parent)
{
    auto *table = new FramedTable(parent);
    auto *layout = new QVBoxLayout(table);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    table->header = header;
    layout->addWidget(header);
    layout->addWidget(view, 1);
    view->viewport()->setAutoFillBackground(false);
    return table;
}

QSize FileTableHeader::sizeHint() const
{
    return {m_name->naturalWidth(), QFontMetrics(themeFont(QStringLiteral("sm"))).height() + themeSpace(QStringLiteral("xs")) * 2};
}

bool FileTableHeader::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view->viewport() && event->type() == QEvent::Resize)
        relayout();
    return QWidget::eventFilter(watched, event);
}

void FileTableHeader::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayout();
}

void FileTableHeader::sortBy(core::FileTreeModel::SortKey key)
{
    using Key = core::FileTreeModel::SortKey;
    Qt::SortOrder order = key == Key::Name || key == Key::Location ? Qt::AscendingOrder : Qt::DescendingOrder;
    if (key == m_model.sortKey())
        order = m_model.sortOrder() == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder;
    m_model.setSort(key, order);
    relayout();
}

void FileTableHeader::relayoutSoon()
{
    if (m_relayoutQueued)
        return;
    m_relayoutQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_relayoutQueued = false;
        relayout();
    });
}

void FileTableHeader::relayout()
{
    using Key = core::FileTreeModel::SortKey;
    // The rows span the viewport, so the header measures the same span and maps it onto itself.
    const QWidget *viewport = m_view->viewport();
    const QPoint origin = viewport->mapTo(m_view->window(), QPoint()) - mapTo(window(), QPoint());
    const QRect row(origin.x(), 0, viewport->width(), height());
    const FileTreeDelegate::Columns columns = FileTreeDelegate::columnsFor(row, &m_model);

    int nameRight = row.right();
    m_size->setVisible(columns.hasSize());
    if (columns.hasSize()) {
        m_size->setGeometry(columns.sizeLeft, 0, columns.sizeRight - columns.sizeLeft + 1, height());
        nameRight = columns.sizeLeft - 1;
    }
    m_modified->setVisible(columns.hasModified());
    if (columns.hasModified()) {
        m_modified->setGeometry(columns.modifiedLeft, 0, columns.modifiedRight - columns.modifiedLeft + 1, height());
        nameRight = std::min(nameRight, columns.modifiedLeft - 1);
    }
    m_location->setVisible(columns.hasLocation());
    if (columns.hasLocation()) {
        m_location->setGeometry(columns.locationLeft, 0, columns.locationRight - columns.locationLeft + 1, height());
        nameRight = std::min(nameRight, columns.locationLeft - 1);
    }
    m_reserved->setVisible(columns.hasReserved());
    if (columns.hasReserved()) {
        m_reserved->setGeometry(columns.reservedLeft, 0, columns.reservedRight - columns.reservedLeft + 1, height());
        nameRight = std::min(nameRight, columns.reservedLeft - 1);
    }
    const int nameLeft = row.left() + m_view->indentation();
    m_name->setGeometry(nameLeft, 0, std::max(0, std::min(m_name->naturalWidth(), nameRight - nameLeft)), height());

    // A column that is no longer shown cannot be the one the list is sorted by.
    if ((m_model.sortKey() == Key::Size && !columns.hasSize() && !m_model.hasSizes())
        || (m_model.sortKey() == Key::Reserved && !m_model.hasLocks())
        || (m_model.sortKey() == Key::Modified && !m_model.hasModifiedTimes())
        || (m_model.sortKey() == Key::Location && !columns.hasLocation()))
        m_model.setSort(Key::Name, Qt::AscendingOrder);
    m_name->setSorted(m_model.sortKey() == Key::Name, m_model.sortOrder());
    m_size->setSorted(m_model.sortKey() == Key::Size, m_model.sortOrder());
    m_reserved->setSorted(m_model.sortKey() == Key::Reserved, m_model.sortOrder());
    m_modified->setSorted(m_model.sortKey() == Key::Modified, m_model.sortOrder());
    m_location->setSorted(m_model.sortKey() == Key::Location, m_model.sortOrder());
}

} // namespace gitease::ui
