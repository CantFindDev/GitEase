#include "ui/shell/MarksLegend.h"

#include "core/i18n/Localization.h"
#include "ui/components/PopupPanel.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The marks, in the order the legend lists them.
enum class Mark { Saved, NotUploaded, Here, NotGotYet, Notes, Dot };

/// One mark drawn at the size the rail draws it, in the current version's colour.
class MarkGlyph final : public QWidget {
public:
    MarkGlyph(Mark mark, QWidget *parent)
        : QWidget(parent)
        , m_mark(mark)
    {
        const int side = Theme::instance().size(QStringLiteral("icon.sm"), 16) + 4;
        setFixedSize(side, side);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Theme &theme = Theme::instance();
        const QColor lane = TimelineDelegate::laneColor(0);
        const QPointF centre = QRectF(rect()).center();
        const qreal node = theme.size(QStringLiteral("lane.node"), 9);
        const int glyph = theme.size(QStringLiteral("glyph"), 12) + 2;
        const QRect icon(int(centre.x()) - glyph / 2, int(centre.y()) - glyph / 2, glyph, glyph);
        switch (m_mark) {
        case Mark::Saved:
            paintNodeGlyph(painter, centre, node, lane, theme.color(QStringLiteral("color.bg.raised")), false, false);
            break;
        case Mark::NotUploaded:
            paintNodeGlyph(painter, centre, node, lane, theme.color(QStringLiteral("color.bg.raised")), true, false);
            break;
        case Mark::Here:
            paintNodeGlyph(painter, centre, node, lane, theme.color(QStringLiteral("color.bg.raised")), false, true);
            break;
        case Mark::NotGotYet:
            painter.drawPixmap(icon, Icons::instance().pixmap(QStringLiteral("get"), glyph, lane));
            break;
        case Mark::Notes:
            painter.drawPixmap(icon, Icons::instance().pixmap(QStringLiteral("note"), glyph, QStringLiteral("color.state.note")));
            break;
        case Mark::Dot: {
            const qreal dot = std::max(6, theme.size(QStringLiteral("glyph"), 12) / 2) / 2.0;
            painter.setPen(Qt::NoPen);
            painter.setBrush(theme.color(QStringLiteral("color.keptWork")));
            painter.drawEllipse(centre, dot, dot);
            break;
        }
        }
    }

private:
    Mark m_mark;
};

/// The wording key of a mark's row, under rail.legend.rows.
QString rowKey(Mark mark)
{
    switch (mark) {
    case Mark::Saved:
        return QStringLiteral("saved");
    case Mark::NotUploaded:
        return QStringLiteral("notUploaded");
    case Mark::Here:
        return QStringLiteral("here");
    case Mark::NotGotYet:
        return QStringLiteral("notGotYet");
    case Mark::Notes:
        return QStringLiteral("notes");
    case Mark::Dot:
        return QStringLiteral("dot");
    }
    return {};
}

} // namespace

MarksLegend::MarksLegend(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    const int padding = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(padding, padding, padding, padding);
    layout->setSpacing(themeSpace(QStringLiteral("md")));

    QFont titleFont = themeFont(QStringLiteral("md"));
    titleFont.setBold(true);
    auto *title = new QLabel(core::L(QStringLiteral("rail.legend.title")), this);
    title->setFont(titleFont);
    layout->addWidget(title);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(themeSpace(QStringLiteral("md")));
    grid->setVerticalSpacing(themeSpace(QStringLiteral("md")));
    QFont nameFont = themeFont(QStringLiteral("md"));
    nameFont.setBold(true);
    int row = 0;
    for (const Mark mark : {Mark::Saved, Mark::NotUploaded, Mark::Here, Mark::NotGotYet, Mark::Notes, Mark::Dot}) {
        const QString key = QStringLiteral("rail.legend.rows.") + rowKey(mark);
        auto *glyph = new MarkGlyph(mark, this);
        glyph->setAccessibleName(core::L(key + QStringLiteral(".shape")));
        auto *name = new QLabel(core::L(key + QStringLiteral(".name")), this);
        name->setFont(nameFont);
        auto *what = new QLabel(core::L(key + QStringLiteral(".what")), this);
        what->setFont(themeFont(QStringLiteral("sm")));
        what->setForegroundRole(QPalette::PlaceholderText);
        name->setAccessibleDescription(core::L(key + QStringLiteral(".shape")) + QStringLiteral(": ") + what->text());
        grid->addWidget(glyph, row, 0, Qt::AlignCenter);
        grid->addWidget(name, row, 1, Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(what, row, 2, Qt::AlignLeft | Qt::AlignVCenter);
        ++row;
    }
    grid->setColumnStretch(2, 1);
    layout->addLayout(grid);
}

void MarksLegend::popup(QWidget *anchor)
{
    auto *panel = new PopupPanel(anchor->window());
    panel->setAttribute(Qt::WA_DeleteOnClose);
    auto *legend = new MarksLegend(panel);
    panel->contentLayout()->addWidget(legend);
    panel->setAccessibleName(core::L(QStringLiteral("rail.legend.title")));
    panel->popup(anchor, legend->sizeHint().width());
}

} // namespace gitease::ui
