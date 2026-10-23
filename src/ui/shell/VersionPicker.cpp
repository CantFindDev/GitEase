#include "ui/shell/VersionPicker.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/Paint.h"
#include "ui/components/PopupPanel.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/tutorial/TourAnchor.h"

#include <QKeyEvent>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

constexpr int kColorRole = Qt::UserRole + 1;
constexpr int kCurrentRole = Qt::UserRole + 2;
constexpr int kDefaultRole = Qt::UserRole + 3;
constexpr int kOnlineRole = Qt::UserRole + 4;

// One version in the popup: its colour dot, its name, its tags, and a tick on the current one.
class VersionRowDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    // Rows as tall as the picker's own row token, so the list reads like the rail.
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {option.rect.width(), Theme::instance().rowHeight(QStringLiteral("row.file"), themeFont(QStringLiteral("md")),
                                                                 themeSpace(QStringLiteral("xs")))};
    }

    // Draws the row from the item's roles; no widget per row.
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Theme &theme = Theme::instance();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        CardStyle style;
        style.radiusToken = QStringLiteral("sm");
        style.fillToken = QStringLiteral("color.bg.hover");
        style.selected = option.state.testFlag(QStyle::State_Selected);
        style.hovered = option.state.testFlag(QStyle::State_MouseOver);
        if (style.selected || style.hovered)
            paintCard(*painter, option.rect, style);

        const int padding = themeSpace(QStringLiteral("sm"));
        QRect content = option.rect.adjusted(padding, 0, -padding, 0);
        const qreal dot = 4.5;
        painter->setPen(Qt::NoPen);
        painter->setBrush(index.data(kColorRole).value<QColor>());
        painter->drawEllipse(QPointF(content.left() + dot, content.center().y()), dot, dot);
        content.setLeft(content.left() + int(dot * 2) + padding);

        // Right-hand side: a tick on the current version, then its tags.
        const QFont small = themeFont(QStringLiteral("sm"));
        if (index.data(kCurrentRole).toBool()) {
            const int icon = theme.size(QStringLiteral("icon.sm"), 16);
            painter->drawPixmap(QRect(content.right() - icon, content.center().y() - icon / 2, icon, icon),
                                Icons::instance().pixmap(QStringLiteral("check"), icon, QStringLiteral("color.accent.text")));
            content.setRight(content.right() - icon - padding);
        }
        QStringList tags;
        if (!index.data(kOnlineRole).toBool())
            tags << core::L(QStringLiteral("rail.version.tagNotOnline"));
        if (index.data(kDefaultRole).toBool())
            tags << core::L(QStringLiteral("rail.version.tagDefault"));
        for (const QString &tag : std::as_const(tags)) {
            const QSizeF size = chipSize(tag, small, ChipStyle::Neutral);
            const QRectF at(content.right() - size.width(), content.center().y() - size.height() / 2, size.width(), size.height());
            paintChip(*painter, at, tag, small, ChipStyle::Neutral);
            content.setRight(int(at.left()) - 4);
        }

        QFont name = themeFont(QStringLiteral("md"));
        name.setBold(index.data(kCurrentRole).toBool());
        painter->setFont(name);
        painter->setPen(theme.color(QStringLiteral("color.text.primary")));
        painter->drawText(content, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(name).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideMiddle, content.width()));
        painter->restore();
    }
};

} // namespace

VersionPicker::VersionPicker(QWidget *parent)
    : QAbstractButton(parent)
    , m_popup(new PopupPanel(this))
    , m_search(m_popup->addSearch(core::L(QStringLiteral("rail.version.find"))))
    , m_list(new QListWidget(m_popup))
    , m_newVersion(new PillButton(core::L(QStringLiteral("rail.version.footerNew")), PillButton::Variant::Ghost, m_popup))
    , m_bringIn(new PillButton(core::L(QStringLiteral("rail.version.footerBringIn")), PillButton::Variant::Ghost, m_popup))
    , m_lineUp(new PillButton(core::L(QStringLiteral("rail.version.footerLineUp")), PillButton::Variant::Ghost, m_popup))
    , m_more(new PillButton(core::L(QStringLiteral("rail.version.footerMore")), PillButton::Variant::Ghost, m_popup))
{
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_list->setItemDelegate(new VersionRowDelegate(m_list));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setMouseTracking(true);
    m_list->viewport()->setAutoFillBackground(false);
    m_list->setAutoFillBackground(false);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_popup->contentLayout()->addWidget(m_list);
    m_newVersion->setIconName(QStringLiteral("new-version"));
    markTourAnchor(m_newVersion, QStringLiteral("versionPicker.new"));
    markTourAnchor(m_list, QStringLiteral("versionPicker.list"));
    m_bringIn->setIconName(QStringLiteral("bring-in"));
    m_lineUp->setIconName(QStringLiteral("line-up"));
    m_lineUp->setToolTip(core::L(QStringLiteral("rail.version.footerLineUpTip")));
    m_more->setIconName(QStringLiteral("more"));
    for (PillButton *button : {m_newVersion, m_bringIn, m_lineUp, m_more}) {
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_popup->footerLayout()->addWidget(button);
    }

    const auto pick = [this](QListWidgetItem *item) {
        if (!item)
            return;
        m_popup->hide();
        emit versionPicked(item->data(Qt::DisplayRole).toString());
    };
    connect(m_list, &QListWidget::itemActivated, this, pick);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        if (const QListWidgetItem *item = m_list->itemAt(position))
            emit versionMenuRequested(item->data(Qt::DisplayRole).toString(), m_list->viewport()->mapToGlobal(position));
    });
    connect(m_list, &QListWidget::itemClicked, this, pick);
    connect(m_search, &SearchField::searchChanged, this, &VersionPicker::fillList);
    // From the search box, Down and Enter reach the list, as in any finder.
    m_search->installEventFilter(this);
    connect(m_search, &QLineEdit::returnPressed, this, [this, pick] {
        if (m_list->count() > 0)
            pick(m_list->currentItem() ? m_list->currentItem() : m_list->item(0));
    });
    connect(m_newVersion, &QPushButton::clicked, this, [this] {
        m_popup->hide();
        emit newVersionRequested();
    });
    connect(m_bringIn, &QPushButton::clicked, this, [this] {
        if (m_bringInMenu)
            m_bringInMenu->popup(m_bringIn->mapToGlobal(QPoint(0, m_bringIn->height())));
    });
    connect(m_lineUp, &QPushButton::clicked, this, [this] {
        m_popup->hide();
        emit lineUpRequested();
    });
    connect(m_more, &QPushButton::clicked, this, [this] {
        if (m_moreMenu)
            m_moreMenu->popup(m_more->mapToGlobal(QPoint(0, m_more->height())));
    });
    connect(this, &QAbstractButton::clicked, this, &VersionPicker::openPopup);
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void VersionPicker::setVersions(const QList<Entry> &entries, bool visiting, const QString &visitingText)
{
    m_entries = entries;
    m_visiting = visiting;
    m_visitingText = visitingText;
    m_placeholder.clear();
    QString current = visiting ? visitingText : QString();
    for (const Entry &entry : entries) {
        if (entry.current && !visiting)
            current = entry.name;
    }
    setAccessibleName(core::L(QStringLiteral("rail.version.label")) + QStringLiteral(": ") + current);
    updateGeometry();
    update();
}

void VersionPicker::setPlaceholder(const QString &text)
{
    m_entries.clear();
    m_placeholder = text;
    update();
}

void VersionPicker::setMenus(QMenu *bringIn, QMenu *more)
{
    m_bringInMenu = bringIn;
    m_moreMenu = more;
}

void VersionPicker::setFooterEnabled(bool newVersion, bool bringIn, bool more)
{
    m_newVersion->setEnabled(newVersion);
    m_bringIn->setEnabled(bringIn);
    m_more->setEnabled(more);
}

QSize VersionPicker::sizeHint() const
{
    const int label = QFontMetrics(themeFont(QStringLiteral("sm"))).height();
    QFont name = themeFont(QStringLiteral("md"));
    name.setBold(true);
    const int height = std::max(Theme::instance().size(QStringLiteral("row.picker"), 32),
                                label + QFontMetrics(name).height() + 2 * themeSpace(QStringLiteral("xs")) + 2);
    return {200, height};
}

void VersionPicker::setLineUpEnabled(bool enabled)
{
    m_lineUp->setEnabled(enabled);
}

void VersionPicker::closePopup()
{
    m_popup->hide();
}

QSize VersionPicker::minimumSizeHint() const
{
    return {120, sizeHint().height()};
}

void VersionPicker::fillList(const QString &filter)
{
    m_list->clear();
    for (const Entry &entry : std::as_const(m_entries)) {
        if (!filter.isEmpty() && !entry.name.contains(filter, Qt::CaseInsensitive))
            continue;
        auto *item = new QListWidgetItem(entry.name, m_list);
        item->setData(kColorRole, entry.color);
        item->setData(kCurrentRole, entry.current && !m_visiting);
        item->setData(kDefaultRole, entry.isDefault);
        item->setData(kOnlineRole, entry.online);
        item->setData(Qt::AccessibleTextRole, entry.name);
    }
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
    const int rows = std::min(8, std::max(1, m_list->count()));
    m_list->setFixedHeight(rows * m_list->sizeHintForRow(0) + 4);
}

void VersionPicker::openPopup()
{
    if (m_entries.isEmpty())
        return;
    m_search->clear();
    fillList({});
    m_popup->popup(this);
}

void VersionPicker::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Space || event->key() == Qt::Key_Return) {
        openPopup();
        return;
    }
    QAbstractButton::keyPressEvent(event);
}

bool VersionPicker::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_search && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Down && m_list->count() > 0) {
        m_list->setFocus();
        return true;
    }
    return QAbstractButton::eventFilter(watched, event);
}

void VersionPicker::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    CardStyle style;
    style.radiusToken = QStringLiteral("sm");
    style.outlined = true;
    style.hovered = underMouse() && isEnabled();
    paintCard(painter, rect(), style);
    if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        paintFocusRing(painter, rect(), theme.radius(QStringLiteral("sm")));

    const int padding = themeSpace(QStringLiteral("sm"));
    QRect content = rect().adjusted(padding + 2, themeSpace(QStringLiteral("xs")), -padding, -themeSpace(QStringLiteral("xs")));
    const int icon = theme.size(QStringLiteral("icon.sm"), 16);
    painter.drawPixmap(QRect(content.right() - icon, content.center().y() - icon / 2, icon, icon),
                       Icons::instance().pixmap(QStringLiteral("chevron-down"), icon, QStringLiteral("color.text.muted")));
    content.setRight(content.right() - icon - padding);

    // The label is part of the control, so it is read out with the value (docs/ui/04 §3).
    const QFont labelFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics labelMetrics(labelFont);
    painter.setFont(labelFont);
    painter.setPen(theme.color(QStringLiteral("color.text.muted")));
    painter.drawText(QRect(content.left(), content.top(), content.width(), labelMetrics.height()),
                     Qt::AlignLeft | Qt::AlignVCenter, core::L(QStringLiteral("rail.version.label")));

    QString value = m_placeholder;
    QColor dot;
    if (m_visiting) {
        value = m_visitingText;
    } else {
        for (const Entry &entry : std::as_const(m_entries)) {
            if (entry.current) {
                value = entry.name;
                dot = entry.color;
            }
        }
    }
    QFont valueFont = themeFont(QStringLiteral("md"));
    valueFont.setBold(true);
    const QFontMetrics valueMetrics(valueFont);
    QRect line(content.left(), content.top() + labelMetrics.height(), content.width(), content.height() - labelMetrics.height());
    if (dot.isValid()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(dot);
        painter.drawEllipse(QPointF(line.left() + 4.5, line.center().y() + 1), 4.5, 4.5);
        line.setLeft(line.left() + 9 + padding);
    }
    painter.setFont(valueFont);
    painter.setPen(theme.color(isEnabled() ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.disabled")));
    painter.drawText(line, Qt::AlignLeft | Qt::AlignVCenter, valueMetrics.elidedText(value, Qt::ElideMiddle, line.width()));
}

} // namespace gitease::ui
