#include "ui/components/SettingsParts.h"

#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace gitease::ui {

void SettingsCard::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.raised");
    style.outlined = true;
    paintCard(painter, rect(), style);
    if (!m_outline.isEmpty()) {
        const qreal radius = Theme::instance().radius(style.radiusToken);
        painter.setPen(QPen(themeColor(m_outline), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }
    painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1.0));
    bool first = true;
    const int inset = themeSpace(QStringLiteral("lg"));
    for (QObject *child : children()) {
        auto *row = qobject_cast<QWidget *>(child);
        if (!row || !row->isVisible())
            continue;
        if (!first)
            painter.drawLine(QPointF(inset, row->y() + 0.5), QPointF(width() - inset, row->y() + 0.5));
        first = false;
    }
}

QLabel *mutedLabel(const QString &text, const QString &fontToken, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setFont(themeFont(fontToken));
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

QWidget *makeSettingsRow(QWidget *parent, const QString &label, const QString &hint, QWidget *control)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    const int padding = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(padding, themeSpace(QStringLiteral("md")), padding, themeSpace(QStringLiteral("md")));
    layout->setSpacing(themeSpace(QStringLiteral("xl")));
    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    QString shown = label;
    if (shown.endsWith(QLatin1Char(':')))
        shown.chop(1);
    auto *name = new QLabel(shown, row);
    name->setFont(themeFont(QStringLiteral("md")));
    name->setWordWrap(true);
    words->addWidget(name);
    if (!hint.isEmpty())
        words->addWidget(mutedLabel(hint, QStringLiteral("sm"), row));
    layout->addLayout(words, 1);
    control->setParent(row);
    control->setAccessibleName(label);
    if (!hint.isEmpty())
        control->setToolTip(hint);
    layout->addWidget(control, 0, Qt::AlignVCenter);
    return row;
}

} // namespace gitease::ui
