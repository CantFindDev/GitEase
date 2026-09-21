#include "ui/widgets/NoticeBar.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QPropertyAnimation>
#include <QLabel>
#include <QLayoutItem>
#include <QPushButton>

namespace gitease::ui {
namespace {

QString toneStyle(NoticeBar::Tone tone)
{
    // Translucent colors read well on both light and dark backgrounds.
    const Theme &theme = Theme::instance();
    switch (tone) {
    case NoticeBar::Tone::Info:
        return theme.tintedBoxCss(QStringLiteral("color.notice.info"),
                                  QStringLiteral("alpha.noticeFill"), QStringLiteral("alpha.noticeBorder"));
    case NoticeBar::Tone::Warning:
        return theme.tintedBoxCss(QStringLiteral("color.notice.warning"),
                                  QStringLiteral("alpha.noticeFill"), QStringLiteral("alpha.noticeBorder"));
    case NoticeBar::Tone::Neutral:
        break;
    }
    return theme.tintedBoxCss(QStringLiteral("color.notice.neutral"),
                              QStringLiteral("alpha.neutralFill"), QStringLiteral("alpha.neutralBorder"));
}

// The colour token a tone is drawn in, for the icon in front of its message.
QString toneColor(NoticeBar::Tone tone)
{
    switch (tone) {
    case NoticeBar::Tone::Info:
        return QStringLiteral("color.notice.info");
    case NoticeBar::Tone::Warning:
        return QStringLiteral("color.notice.warning");
    case NoticeBar::Tone::Neutral:
        break;
    }
    return QStringLiteral("color.notice.neutral");
}

// The picture a tone carries when the caller does not ask for one of its own.
QString toneIcon(NoticeBar::Tone tone)
{
    switch (tone) {
    case NoticeBar::Tone::Info:
        return QStringLiteral("info");
    case NoticeBar::Tone::Warning:
        return QStringLiteral("warning");
    case NoticeBar::Tone::Neutral:
        break;
    }
    return QStringLiteral("info");
}

} // namespace

NoticeBar::NoticeBar(Tone tone, QWidget *parent)
    : QWidget(parent)
    , m_tone(tone)
    , m_iconName(toneIcon(tone))
    , m_icon(new QLabel(this))
    , m_text(new QLabel(this))
    , m_buttons(new QHBoxLayout)
{
    setObjectName(QStringLiteral("noticeBar"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#noticeBar { %1 }").arg(toneStyle(tone)));
    m_text->setWordWrap(true);
    m_text->setTextFormat(Qt::PlainText);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")),
                               themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")));
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_icon, 0, Qt::AlignTop);
    layout->addWidget(m_text, 1);
    layout->addLayout(m_buttons);
}

void NoticeBar::setText(const QString &text)
{
    m_text->setText(text);
    refreshIcon();
}

void NoticeBar::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // A bar that appears out of nowhere is easy to miss; one that fades in is not. With animations
    // off the duration is 0, which Qt plays as "already finished".
    const int ms = Motion::duration(QStringLiteral("normal"));
    if (ms <= 0)
        return;
    auto *fade = new QGraphicsOpacityEffect(this);
    setGraphicsEffect(fade);
    auto *animation = new QPropertyAnimation(fade, "opacity", this);
    animation->setDuration(ms);
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    // The effect goes away afterwards, so nothing pays for it while the bar just sits there.
    connect(animation, &QPropertyAnimation::finished, this, [this] { setGraphicsEffect(nullptr); });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void NoticeBar::setIconName(const QString &name)
{
    m_iconName = name;
    refreshIcon();
}

void NoticeBar::refreshIcon()
{
    // Sized to the text beside it, so the bar still reads when the system font is bigger.
    const int size = m_text->fontMetrics().height() + 2;
    m_icon->setPixmap(themeIconPixmap(m_iconName, size, toneColor(m_tone)));
    m_icon->setAccessibleName(m_iconName);
}

QPushButton *NoticeBar::addButton(const QString &text)
{
    auto *button = new QPushButton(text, this);
    m_buttons->addWidget(button);
    return button;
}

void NoticeBar::clearButtons()
{
    // deleteLater: a button may still be handling its own click (e.g. showing a confirmation).
    while (QLayoutItem *item = m_buttons->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}

} // namespace gitease::ui
