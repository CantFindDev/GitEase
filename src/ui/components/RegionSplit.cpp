#include "ui/components/RegionSplit.h"

#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// What a dragged region carries: which RegionSplit it belongs to, so no other screen accepts it.
constexpr QLatin1StringView kRegionMime{"application/x-gitease-region"};

/// The four sides in the order the menu lists them.
constexpr core::RegionSlot kSlots[] = {core::RegionSlot::Right, core::RegionSlot::Bottom, core::RegionSlot::Left,
                                       core::RegionSlot::Top};

QString slotWords(core::RegionSlot slot)
{
    return core::L(QStringLiteral("layout.slot.") + core::slotName(slot));
}

} // namespace

RegionLayouts &RegionLayouts::instance()
{
    static RegionLayouts layouts;
    return layouts;
}

/// Shows where a dragged region would land: the four sides faintly, the one under the pointer
/// filled in the accent colour with the words for it.
class RegionSplit::DropOverlay final : public QWidget {
public:
    explicit DropOverlay(QWidget *parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    void showAt(core::RegionSlot slot)
    {
        m_slot = slot;
        if (!isVisible()) {
            raise();
            show();
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme &theme = Theme::instance();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRect all = rect().adjusted(4, 4, -4, -4);
        QColor wash = theme.color(QStringLiteral("color.bg.canvas"));
        wash.setAlphaF(0.55f);
        painter.fillRect(rect(), wash);
        QColor accent = theme.color(QStringLiteral("color.accent.base"));
        for (core::RegionSlot slot : kSlots) {
            const QRect area = half(all, slot);
            QColor fill = accent;
            fill.setAlphaF(slot == m_slot ? 0.35f : 0.06f);
            painter.setPen(QPen(accent, slot == m_slot ? 2 : 1, slot == m_slot ? Qt::SolidLine : Qt::DashLine));
            painter.setBrush(fill);
            painter.drawRoundedRect(area.adjusted(2, 2, -2, -2), theme.radius(QStringLiteral("md")), theme.radius(QStringLiteral("md")));
        }
        QFont font = themeFont(QStringLiteral("lg"));
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(theme.color(QStringLiteral("color.text.primary")));
        painter.drawText(half(all, m_slot), Qt::AlignCenter, core::L(QStringLiteral("layout.dropHere"), {{QStringLiteral("side"), slotWords(m_slot)}}));
    }

private:
    /// The part of `all` the movable region would take in `slot`.
    static QRect half(const QRect &all, core::RegionSlot slot)
    {
        switch (slot) {
        case core::RegionSlot::Right:
            return QRect(all.center().x(), all.top(), all.width() / 2, all.height());
        case core::RegionSlot::Left:
            return QRect(all.left(), all.top(), all.width() / 2, all.height());
        case core::RegionSlot::Top:
            return QRect(all.left(), all.top(), all.width(), all.height() / 2);
        case core::RegionSlot::Bottom:
            break;
        }
        return QRect(all.left(), all.center().y(), all.width(), all.height() / 2);
    }

    core::RegionSlot m_slot = core::RegionSlot::Right;
};

RegionSplit::RegionSplit(const QString &screen, QWidget *fixedRegion, QWidget *movableRegion, const QString &movableName,
                         app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_screen(screen)
    , m_settings(settings)
    , m_fixed(fixedRegion)
    , m_movable(new QWidget(this))
    , m_grip(new QToolButton(m_movable))
    , m_splitter(new QSplitter(this))
    , m_overlay(new DropOverlay(this))
{
    setAcceptDrops(true);

    m_grip->setIcon(themeIcon(QStringLiteral("drag-handle")));
    m_grip->setText(movableName);
    m_grip->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_grip->setAutoRaise(true);
    m_grip->setFont(themeFont(QStringLiteral("sm")));
    m_grip->setCursor(Qt::OpenHandCursor);
    m_grip->setToolTip(core::L(QStringLiteral("layout.gripHint")));
    m_grip->setAccessibleName(core::L(QStringLiteral("layout.gripName"), {{QStringLiteral("region"), movableName}}));
    m_grip->installEventFilter(this);

    auto *strip = new QHBoxLayout;
    strip->setContentsMargins(0, 0, 0, 0);
    strip->addWidget(m_grip);
    strip->addStretch(1);
    auto *movableLayout = new QVBoxLayout(m_movable);
    movableLayout->setContentsMargins(0, 0, 0, 0);
    movableLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    movableLayout->addLayout(strip);
    movableLayout->addWidget(movableRegion, 1);

    fixedRegion->setParent(m_splitter);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(themeSpace(QStringLiteral("lg")));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_splitter);

    apply(core::readArrangement(m_settings.regionArrangement(m_screen)));
    connect(m_splitter, &QSplitter::splitterMoved, this, [this] { save(); });

    RegionLayouts &layouts = RegionLayouts::instance();
    connect(&layouts, &RegionLayouts::changed, this, [this](const QString &changedScreen, const QObject *source) {
        if (changedScreen == m_screen && source != this)
            apply(core::readArrangement(m_settings.regionArrangement(m_screen)));
    });
    connect(&layouts, &RegionLayouts::resetAll, this, [this] { apply({}); });
    connect(&layouts, &RegionLayouts::placeAll, this, [this](core::RegionSlot slot) {
        apply({slot, {}});
        m_settings.setRegionArrangement(m_screen, core::writeArrangement(m_arrangement));
    });
}

void RegionSplit::apply(const core::RegionArrangement &arrangement)
{
    m_arrangement = arrangement;
    m_splitter->setOrientation(core::isSideBySide(arrangement.slot) ? Qt::Horizontal : Qt::Vertical);
    const bool movableFirst = core::movableComesFirst(arrangement.slot);
    m_splitter->insertWidget(movableFirst ? 0 : 1, m_movable);
    m_splitter->insertWidget(movableFirst ? 1 : 0, m_fixed);
    QList<int> sizes = arrangement.sizes;
    if (sizes.size() != 2) {
        const int total = core::isSideBySide(arrangement.slot) ? std::max(width(), 1000) : std::max(height(), 800);
        sizes = core::isSideBySide(arrangement.slot) ? QList<int>{total * 2 / 5, total * 3 / 5} : QList<int>{total / 2, total / 2};
    }
    m_splitter->setSizes(movableFirst ? QList<int>{sizes.at(1), sizes.at(0)} : sizes);
    m_splitter->setStretchFactor(movableFirst ? 1 : 0, 2);
    m_splitter->setStretchFactor(movableFirst ? 0 : 1, 3);
}

void RegionSplit::save()
{
    const QList<int> sizes = m_splitter->sizes();
    if (sizes.size() == 2) {
        const bool movableFirst = core::movableComesFirst(m_arrangement.slot);
        m_arrangement.sizes = movableFirst ? QList<int>{sizes.at(1), sizes.at(0)} : sizes;
    }
    m_settings.setRegionArrangement(m_screen, core::writeArrangement(m_arrangement));
    emit RegionLayouts::instance().changed(m_screen, this);
}

void RegionSplit::moveTo(core::RegionSlot slot)
{
    apply({slot, {}});
    m_settings.setRegionArrangement(m_screen, core::writeArrangement(m_arrangement));
    emit RegionLayouts::instance().changed(m_screen, this);
}

core::RegionSlot RegionSplit::slotAt(const QPoint &position) const
{
    const qreal x = qreal(position.x()) / std::max(1, width());
    const qreal y = qreal(position.y()) / std::max(1, height());
    const qreal distances[] = {1 - x, 1 - y, x, y}; // right, bottom, left, top: the order of kSlots
    int nearest = 0;
    for (int i = 1; i < 4; ++i) {
        if (distances[i] < distances[nearest])
            nearest = i;
    }
    return kSlots[nearest];
}

bool RegionSplit::carriesMine(const QMimeData *payload) const
{
    return payload && payload->data(QString(kRegionMime)) == QByteArray::number(quintptr(this));
}

void RegionSplit::dragEnterEvent(QDragEnterEvent *event)
{
    if (!carriesMine(event->mimeData()))
        return;
    event->acceptProposedAction();
    m_overlay->setGeometry(rect());
    m_overlay->showAt(slotAt(event->position().toPoint()));
}

void RegionSplit::dragMoveEvent(QDragMoveEvent *event)
{
    if (!carriesMine(event->mimeData()))
        return;
    event->acceptProposedAction();
    m_overlay->showAt(slotAt(event->position().toPoint()));
}

void RegionSplit::dragLeaveEvent(QDragLeaveEvent *)
{
    m_overlay->hide();
}

void RegionSplit::dropEvent(QDropEvent *event)
{
    m_overlay->hide();
    if (!carriesMine(event->mimeData()))
        return;
    event->acceptProposedAction();
    const core::RegionSlot slot = slotAt(event->position().toPoint());
    if (slot != m_arrangement.slot)
        moveTo(slot);
}

void RegionSplit::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_overlay->setGeometry(rect());
}

bool RegionSplit::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_grip)
        return QWidget::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            m_pressed = true;
            m_pressAt = mouse->position().toPoint();
        }
        return true;
    }
    case QEvent::MouseMove: {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (m_pressed && (mouse->position().toPoint() - m_pressAt).manhattanLength() >= QApplication::startDragDistance()) {
            m_pressed = false;
            startDrag();
        }
        return true;
    }
    case QEvent::MouseButtonRelease:
        if (m_pressed) {
            m_pressed = false;
            showSlotMenu();
        }
        return true;
    case QEvent::KeyPress: {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Space || key == Qt::Key_Return || key == Qt::Key_Enter) {
            showSlotMenu();
            return true;
        }
        break;
    }
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void RegionSplit::startDrag()
{
    auto *payload = new QMimeData;
    payload->setData(QString(kRegionMime), QByteArray::number(quintptr(this)));
    auto *drag = new QDrag(this);
    drag->setMimeData(payload);
    const QPixmap picture = m_movable->grab().scaled(260, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    drag->setPixmap(picture);
    drag->setHotSpot(QPoint(picture.width() / 2, 12));
    drag->exec(Qt::MoveAction);
    m_overlay->hide();
}

void RegionSplit::showSlotMenu()
{
    QMenu menu(this);
    for (core::RegionSlot slot : kSlots) {
        QAction *action = menu.addAction(core::L(QStringLiteral("layout.putOn"), {{QStringLiteral("side"), slotWords(slot)}}));
        action->setCheckable(true);
        action->setChecked(slot == m_arrangement.slot);
        connect(action, &QAction::triggered, this, [this, slot] { moveTo(slot); });
    }
    menu.exec(m_grip->mapToGlobal(QPoint(0, m_grip->height())));
}

} // namespace gitease::ui
