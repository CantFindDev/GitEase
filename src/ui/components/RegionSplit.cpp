#include "ui/components/RegionSplit.h"

#include "app/settings/AppSettings.h"
#include "core/model/FileTreeModel.h"
#include "core/i18n/Localization.h"
#include "ui/components/RowDelegateBase.h"
#include "ui/components/Buttons.h"
#include "ui/components/Paint.h"
#include "ui/shell/Shortcuts.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/tutorial/TourAnchor.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// What a dragged region carries: which RegionSplit it belongs to, so no other screen accepts it.
constexpr QLatin1StringView kRegionMime{"application/x-gitease-region"};

/// The four sides in the order the menu lists them.
constexpr core::RegionSlot kSlots[] = {core::RegionSlot::Right, core::RegionSlot::Bottom, core::RegionSlot::Left,
                                       core::RegionSlot::Top};

/// The narrowest the floating viewer gets, and how much of the screen it always leaves uncovered so
/// there is somewhere to click it away. Window sizes, like a dialog's minimum width, not tokens.
constexpr int kFloatMin = 320;
constexpr int kFloatKeep = 120;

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

void RegionLayouts::setRailHidden(bool hidden)
{
    if (hidden == m_railHidden)
        return;
    m_railHidden = hidden;
    emit railHiddenChanged(hidden);
}

void RegionLayouts::setRailSectionsFolded(bool folded)
{
    if (folded == m_railSectionsFolded)
        return;
    m_railSectionsFolded = folded;
    emit railSectionsFoldedChanged(folded);
}

void RegionLayouts::setRailOnRight(bool onRight)
{
    if (onRight == m_railOnRight)
        return;
    m_railOnRight = onRight;
    emit railSideChanged(onRight);
}

void RegionLayouts::setViewerPinned(bool pinned)
{
    if (pinned == m_viewerPinned)
        return;
    m_viewerPinned = pinned;
    emit viewerPinnedChanged(pinned);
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

/// The raised body the Content Viewer floats in while unpinned, drawn like the snapshot details over
/// "All versions". Its left edge drags to make it wider or narrower.
class RegionSplit::FloatFrame final : public QWidget {
public:
    explicit FloatFrame(RegionSplit *owner)
        : QWidget(owner)
        , m_owner(owner)
        , m_body(new QVBoxLayout(this))
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setMouseTracking(true);
        const int inset = raisedPanelMargin() + themeSpace(QStringLiteral("sm"));
        m_body->setContentsMargins(inset, inset, inset, inset);
        connect(&Theme::instance(), &Theme::changed, this, [this] {
            m_background = QPixmap();
            update();
        });
        hide();
    }

    QVBoxLayout *body() const { return m_body; }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        const qreal dpr = devicePixelRatioF();
        if (m_background.isNull() || m_background.size() != size() * dpr) {
            m_background = QPixmap(size() * dpr);
            m_background.setDevicePixelRatio(dpr);
            m_background.fill(Qt::transparent);
            QPainter background(&m_background);
            paintRaisedPanel(background, rect(), raisedPanelMargin());
        }
        QPainter painter(this);
        const QRect dirty = event->rect();
        painter.drawPixmap(dirty, m_background, QRectF(QPointF(dirty.topLeft()) * dpr, QSizeF(dirty.size()) * dpr));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_resizing = event->button() == Qt::LeftButton && onHandle(event->position().toPoint());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_resizing) {
            if (onHandle(event->position().toPoint()))
                setCursor(Qt::SizeHorCursor);
            else
                unsetCursor();
            return;
        }
        const int total = std::max(1, m_owner->width());
        const int extent = total - m_owner->mapFromGlobal(event->globalPosition().toPoint()).x();
        m_owner->m_floatShare = std::clamp(double(extent) / total, 0.1, 1.0);
        m_owner->placeFloat();
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (m_resizing)
            m_owner->m_settings.setViewerFloatShare(m_owner->m_floatShare);
        m_resizing = false;
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            m_owner->dismiss();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    /// Whether `position` is on the strip along the left edge, outside the viewer itself.
    bool onHandle(const QPoint &position) const { return position.x() < m_body->contentsMargins().left(); }

    RegionSplit *m_owner;
    QVBoxLayout *m_body;
    bool m_resizing = false;
    /// The shadow and body drawn once per size and theme; a repaint copies only what it needs.
    QPixmap m_background;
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
    , m_float(new FloatFrame(this))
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

    m_pin = new IconButton(QStringLiteral("pin"), core::L(QStringLiteral("layout.pin")), m_movable);
    markTourAnchor(m_pin, QStringLiteral("viewer.pin"));
    markTourAnchor(m_movable, QStringLiteral("viewer.frame"));
    m_pin->setCheckable(true);
    m_pin->setChecked(true);
    connect(m_pin, &QToolButton::clicked, this, [](bool pinned) { RegionLayouts::instance().setViewerPinned(pinned); });

    auto *strip = new QHBoxLayout;
    strip->setContentsMargins(0, 0, 0, 0);
    strip->addWidget(m_grip);
    strip->addStretch(1);
    strip->addWidget(m_pin);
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
    connect(&layouts, &RegionLayouts::viewerPinnedChanged, this, &RegionSplit::setPinned);
    m_floatShare = m_settings.viewerFloatShare();
    setPinned(layouts.viewerPinned());
}

void RegionSplit::apply(const core::RegionArrangement &arrangement)
{
    m_arrangement = arrangement;
    const bool docked = m_wantsPinned && hasRoomToDock();
    if (docked && !m_pinned) {
        dock(true);
        return;
    }
    if (!docked && m_pinned)
        dock(false);
    if (!m_pinned) {
        m_splitter->insertWidget(0, m_fixed);
        if (m_float->isVisible())
            placeFloat();
        return;
    }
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
    m_movable->show();
}

void RegionSplit::save()
{
    const QList<int> sizes = m_splitter->sizes();
    if (m_pinned && sizes.size() == 2) {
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

void RegionSplit::setPinned(bool pinned)
{
    m_wantsPinned = pinned;
    m_pin->setChecked(pinned);
    const QString tip = Shortcuts::tip(core::L(pinned ? QStringLiteral("layout.unpin") : QStringLiteral("layout.pin")),
                                       QStringLiteral("toggleViewer"));
    m_pin->setToolTip(tip);
    m_pin->setAccessibleName(tip);
    dock(pinned && hasRoomToDock());
}

bool RegionSplit::hasRoomToDock() const
{
    if (!isVisible() || !core::isSideBySide(m_arrangement.slot))
        return true;
    const Theme &theme = Theme::instance();
    return width() >= theme.size(QStringLiteral("pane.workspaceMin"), 380) + theme.size(QStringLiteral("pane.inspectorMin"), 300)
                          + m_splitter->handleWidth();
}

void RegionSplit::dock(bool docked)
{
    if (docked == m_pinned)
        return;
    m_pinned = docked;
    if (docked) {
        qApp->removeEventFilter(this);
        m_float->hide();
        apply(m_arrangement);
        return;
    }
    const bool shown = isVisible();
    m_float->body()->addWidget(m_movable);
    m_movable->show();
    if (shown)
        reveal();
}

void RegionSplit::placeFloat()
{
    const int total = width();
    const int least = std::min(kFloatMin, total);
    const int extent = std::clamp(int(total * m_floatShare), least, std::max(least, total - kFloatKeep));
    m_float->setGeometry(total - extent, 0, extent, height());
}

RegionSplit::~RegionSplit()
{
    // The lists are deleted with the children, after m_lists is gone; their "destroyed" handler would
    // then write into freed memory.
    for (QAbstractItemView *list : std::as_const(m_lists)) {
        list->removeEventFilter(this);
        disconnect(list, nullptr, this, nullptr);
    }
    m_lists.clear();
}

void RegionSplit::watchList(QAbstractItemView *list)
{
    m_lists.append(list);
    list->installEventFilter(this);
    const auto open = [this](const QModelIndex &index) {
        if (isFile(index))
            reveal();
    };
    connect(list, &QAbstractItemView::clicked, this, [list, open](const QModelIndex &index) {
        if (!RowDelegateBase::takeControlClick(list))
            open(index);
    });
    connect(list, &QAbstractItemView::activated, this, open);
    connect(list->selectionModel(), &QItemSelectionModel::currentChanged, this, [this, list](const QModelIndex &current) {
        if (m_keyList == list && isFile(current))
            reveal();
    });
    connect(list, &QObject::destroyed, this, [this, list] { m_lists.removeAll(list); });
}

bool RegionSplit::isFile(const QModelIndex &index)
{
    if (!index.isValid())
        return false;
    // A file list knows its folders: a file with its Unity .meta nested under it is still a file, and
    // an FMOD project's row opens like one (docs/16).
    if (qobject_cast<const core::FileTreeModel *>(index.model()))
        return (!index.data(core::FileTreeModel::IsFolderRole).toBool() || index.data(core::FileTreeModel::FmodProjectRole).toBool()) && index.data(core::FileTreeModel::PathRole).isValid()
            && !index.data(core::FileTreeModel::PathRole).toString().isEmpty();
    return !index.model()->hasChildren(index);
}

void RegionSplit::reveal()
{
    if (m_pinned)
        return;
    placeFloat();
    m_float->show();
    m_float->raise();
    qApp->installEventFilter(this);
}

void RegionSplit::dismiss()
{
    if (m_pinned || !m_float->isVisible())
        return;
    qApp->removeEventFilter(this);
    m_float->hide();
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
    fitDocking();
    if (m_float->isVisible())
        placeFloat();
}

void RegionSplit::fitDocking()
{
    const bool wasDocked = m_pinned;
    dock(m_wantsPinned && hasRoomToDock());
    if (wasDocked && !m_pinned)
        dismiss();
}

void RegionSplit::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    fitDocking();
}

void RegionSplit::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (!event->spontaneous())
        dismiss();
}

bool RegionSplit::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType() && m_float->isVisible()) {
        auto *widget = static_cast<QWidget *>(watched);
        bool keep = widget->window() != window() || widget == m_float || m_float->isAncestorOf(widget);
        // Something floating over the window rather than part of it (the tutorial's bubble) keeps it open too.
        for (QWidget *parent = widget; parent && !keep; parent = parent->parentWidget())
            keep = parent->property("giteaseFloatsOver").toBool();
        for (QAbstractItemView *list : std::as_const(m_lists)) {
            if (widget == list->viewport())
                keep = keep || isFile(list->indexAt(static_cast<QMouseEvent *>(event)->position().toPoint()));
        }
        if (!keep)
            dismiss();
    }
    if (event->type() == QEvent::KeyPress && m_lists.contains(watched)) {
        m_keyList = static_cast<QAbstractItemView *>(watched);
        QTimer::singleShot(0, this, [this] { m_keyList = nullptr; });
        return false;
    }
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
