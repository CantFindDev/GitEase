#include "ui/widgets/NoticeBar.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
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

} // namespace

NoticeBar::NoticeBar(Tone tone, QWidget *parent)
    : QWidget(parent)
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
    layout->addWidget(m_text, 1);
    layout->addLayout(m_buttons);
}

void NoticeBar::setText(const QString &text)
{
    m_text->setText(text);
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
