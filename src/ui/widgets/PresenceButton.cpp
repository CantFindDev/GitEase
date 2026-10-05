#include "ui/widgets/PresenceButton.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QMenu>
#include <QPainter>

namespace gitease::ui {
namespace {

/// The token of a status's dot colour.
QString dotToken(core::PresenceStatus status)
{
    return QStringLiteral("color.presence.") + core::Presence::statusKey(status);
}

/// A round dot in the status's colour, for the menu.
QIcon statusDot(core::PresenceStatus status)
{
    const int size = themeSpace(QStringLiteral("md"));
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(themeColor(dotToken(status)));
    painter.drawEllipse(QRectF(size * 0.2, size * 0.2, size * 0.6, size * 0.6));
    return QIcon(pixmap);
}

/// This person's avatar with a dot in `status`'s colour on its corner.
QPixmap ownBadge(core::PresenceStatus status, int side)
{
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap pixmap(QSize(side, side) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const Profile &profile = Profile::instance();
    paintAvatar(painter, QRectF(0, 0, side, side), profile.name(), profile.email(), profile.picture());
    const qreal dot = side * 0.42;
    const QRectF corner(side - dot, side - dot, dot, dot);
    painter.setPen(QPen(themeColor(QStringLiteral("color.bg.base")), side * 0.08));
    painter.setBrush(themeColor(dotToken(status)));
    painter.drawEllipse(corner);
    return pixmap;
}

/// What choosing the status does.
QString statusHint(core::PresenceStatus status)
{
    return core::L(QStringLiteral("presence.") + core::Presence::statusKey(status) + QStringLiteral("Hint"));
}

} // namespace

QString presenceStatusName(core::PresenceStatus status)
{
    return core::L(QStringLiteral("presence.") + core::Presence::statusKey(status));
}

PresenceButton::PresenceButton(QWidget *parent)
    : QToolButton(parent)
{
    setAutoRaise(true);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    QFont nameFont = themeFont(QStringLiteral("md"));
    nameFont.setBold(true);
    setFont(nameFont);

    auto *menu = new QMenu(this);
    QAction *editProfile = menu->addAction(themeIcon(QStringLiteral("account")), core::L(QStringLiteral("profile.editMore")));
    editProfile->setIconVisibleInMenu(true);
    editProfile->setToolTip(core::L(QStringLiteral("profile.editHint")));
    connect(editProfile, &QAction::triggered, this, &PresenceButton::profileRequested);
    QAction *switchProfile = menu->addAction(themeIcon(QStringLiteral("switch-profile")), core::L(QStringLiteral("profiles.switchMore")));
    switchProfile->setIconVisibleInMenu(true);
    switchProfile->setToolTip(core::L(QStringLiteral("profiles.switchHint")));
    connect(switchProfile, &QAction::triggered, this, [] { Profile::instance().requestPicker(); });
    menu->addSeparator();
    // Status ▸ with the coloured dots, Discord-style; its own dot is the status now. macOS hides menu
    // icons unless each action asks to show it.
    QMenu *statusMenu = menu->addMenu(core::L(QStringLiteral("profile.status")));
    statusMenu->setToolTipsVisible(true);
    statusMenu->menuAction()->setIconVisibleInMenu(true);
    const auto showStatus = [statusMenu](core::PresenceStatus status) {
        statusMenu->menuAction()->setIcon(statusDot(status));
        for (QAction *choice : statusMenu->actions())
            choice->setChecked(core::PresenceStatus(choice->data().toInt()) == PresenceTracker::instance().chosen());
    };
    for (core::PresenceStatus status : {core::PresenceStatus::Online, core::PresenceStatus::DoNotDisturb, core::PresenceStatus::Invisible}) {
        QAction *choice = statusMenu->addAction(statusDot(status), presenceStatusName(status));
        choice->setIconVisibleInMenu(true);
        choice->setCheckable(true);
        choice->setData(int(status));
        choice->setToolTip(statusHint(status));
        connect(choice, &QAction::triggered, this, [status] { PresenceTracker::instance().choose(status); });
    }
    connect(&PresenceTracker::instance(), &PresenceTracker::statusChanged, statusMenu, showStatus);
    showStatus(PresenceTracker::instance().effective());
    menu->addSeparator();
    QMenu *mute = menu->addMenu(core::L(QStringLiteral("presence.muteMenu")));
    mute->setToolTipsVisible(true);
    connect(mute, &QMenu::aboutToShow, this, [this, mute] {
        mute->clear();
        for (const core::PresenceRecord &person : std::as_const(m_team)) {
            if (person.userId.isEmpty())
                continue;
            QAction *entry = mute->addAction(person.name);
            entry->setCheckable(true);
            entry->setChecked(PresenceTracker::instance().isMuted(person.userId));
            entry->setToolTip(core::L(QStringLiteral("presence.muteHint")));
            const QString userId = person.userId;
            connect(entry, &QAction::toggled, this, [userId](bool on) { PresenceTracker::instance().setMuted(userId, on); });
        }
        if (mute->isEmpty())
            mute->addAction(core::L(QStringLiteral("presence.muteNobody")))->setEnabled(false);
    });
    menu->setToolTipsVisible(true);
    connect(this, &QToolButton::clicked, this, [this, menu] {
        menu->popup(mapToGlobal(QPoint(0, -menu->sizeHint().height())));
    });

    connect(&PresenceTracker::instance(), &PresenceTracker::statusChanged, this, &PresenceButton::showOwnStatus);
    connect(&Profile::instance(), &Profile::changed, this, [this] { showOwnStatus(PresenceTracker::instance().effective()); });
    showOwnStatus(PresenceTracker::instance().effective());
}

void PresenceButton::lineUpWith(int iconLeft, int iconSize, int textLeft)
{
    m_iconLeft = iconLeft;
    m_iconSize = iconSize;
    m_textLeft = textLeft;
    update();
}

int PresenceButton::pictureSide() const
{
    return std::max(Theme::instance().size(QStringLiteral("avatar.md"), 24), fontMetrics().height() * 3 / 2);
}

void PresenceButton::changeEvent(QEvent *event)
{
    QToolButton::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        showOwnStatus(PresenceTracker::instance().effective());
        updateGeometry();
    }
}

QSize PresenceButton::sizeHint() const
{
    return {120, pictureSide() + 2 * themeSpace(QStringLiteral("xs"))};
}

QSize PresenceButton::minimumSizeHint() const
{
    return {pictureSide() + 2 * themeSpace(QStringLiteral("sm")), sizeHint().height()};
}

void PresenceButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (underMouse() || isDown()) {
        CardStyle style;
        style.fillToken = QStringLiteral("color.bg.base");
        style.hovered = true;
        paintCard(painter, rect(), style);
    }
    const Theme &theme = Theme::instance();
    const int padding = themeSpace(QStringLiteral("sm"));
    const int side = pictureSide();
    const int iconLeft = m_iconLeft >= 0 ? m_iconLeft + m_iconSize / 2 - side / 2 : padding + 2;
    painter.drawPixmap(QPoint(iconLeft, (height() - side) / 2), m_badge);
    // The name starts after the picture, which can be wider than the icons it lines up with.
    const int textLeft = std::max(m_iconLeft >= 0 ? m_textLeft : 0, iconLeft + side + padding);
    const QRect textRect(textLeft, 0, std::max(0, width() - textLeft - padding), height());
    painter.setFont(font());
    painter.setPen(theme.color(QStringLiteral("color.text.primary")));
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                     fontMetrics().elidedText(m_name, Qt::ElideRight, textRect.width()));
    if (hasFocus())
        paintFocusRing(painter, rect(), theme.radius(QStringLiteral("md")));
}

void PresenceButton::showOwnStatus(core::PresenceStatus status)
{
    m_badge = ownBadge(status, pictureSide());
    const QString name = Profile::instance().name();
    m_name = name.isEmpty() ? presenceStatusName(status) : name;
    setText(m_name);
    update();
    const QString tip = core::L(QStringLiteral("presence.buttonHint")) + QStringLiteral("\n") + presenceStatusName(status);
    setToolTip(tip);
    setAccessibleName(m_name + QStringLiteral(", ") + presenceStatusName(status));
}

} // namespace gitease::ui
