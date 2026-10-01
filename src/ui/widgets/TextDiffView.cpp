#include "ui/widgets/TextDiffView.h"
#include "ui/theme/Theme.h"

#include <QPaintEvent>
#include <QPainter>
#include <QTextBlock>
#include <QTextLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The strip left of the text that holds the line numbers; TextDiffView paints it.
class DiffGutter final : public QWidget {
public:
    explicit DiffGutter(TextDiffView *view)
        : QWidget(view)
        , m_view(view)
    {
    }

    QSize sizeHint() const override { return {m_view->gutterWidth(), 0}; }

protected:
    void paintEvent(QPaintEvent *event) override { m_view->paintGutter(event); }

private:
    TextDiffView *m_view;
};

} // namespace

TextDiffView::TextDiffView(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_gutter(new DiffGutter(this))
{
    setReadOnly(true);
    setFont(themeMonoFont(QStringLiteral("md")));
    setLineWrapMode(QPlainTextEdit::WidgetWidth); // writers work with long paragraphs
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &rect, int dy) {
        if (dy != 0)
            m_gutter->scroll(0, dy);
        else
            m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
    });
    connect(&Theme::instance(), &Theme::changed, this, [this] {
        updateGutterWidth();
        m_gutter->update();
    });
    updateGutterWidth();
}

void TextDiffView::showHunks(const QList<core::DiffHunk> &hunks, bool asFile)
{
    // Translucent colors blend with whatever the theme's background is.
    const QColor addedColor(46, 160, 67, 60);
    const QColor removedColor(248, 81, 73, 60);
    const QColor headerColor = palette().color(QPalette::PlaceholderText);

    QStringList lines;
    struct Highlight {
        int line;
        QColor background;
        bool header;
    };
    QList<Highlight> highlights;
    m_numbers.clear();
    m_twoColumns = !asFile;
    int highest = 0;

    for (const core::DiffHunk &hunk : hunks) {
        if (!lines.isEmpty() || hunk.oldStart > 1 || hunk.newStart > 1) {
            highlights.append({int(lines.size()), QColor(), true});
            lines.append(hunk.header.isEmpty() ? QStringLiteral("⋯") : QStringLiteral("⋯  %1").arg(hunk.header));
            m_numbers.append(LineNumbers());
        }
        for (const core::DiffLine &line : hunk.lines) {
            highest = std::max({highest, line.oldNumber, line.newNumber});
            if (asFile) {
                m_numbers.emplaceBack(0, std::max(line.newNumber, line.oldNumber));
                lines.append(line.text);
                continue;
            }
            QChar marker = QLatin1Char(' ');
            if (line.type == core::DiffLine::Type::Added) {
                marker = QLatin1Char('+');
                highlights.append({int(lines.size()), addedColor, false});
            } else if (line.type == core::DiffLine::Type::Removed) {
                marker = QLatin1Char('-');
                highlights.append({int(lines.size()), removedColor, false});
            }
            m_numbers.emplaceBack(line.oldNumber, line.newNumber);
            lines.append(marker + QStringLiteral(" ") + line.text);
        }
    }
    m_digits = int(QString::number(std::max(highest, 1)).size());
    updateGutterWidth();

    setPlainText(lines.join(QLatin1Char('\n')));

    QList<QTextEdit::ExtraSelection> selections;
    selections.reserve(highlights.size());
    for (const Highlight &highlight : std::as_const(highlights)) {
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(document()->findBlockByNumber(highlight.line));
        if (highlight.header) {
            selection.format.setForeground(headerColor);
        } else {
            selection.format.setBackground(highlight.background);
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        }
        if (highlight.header)
            selection.cursor.select(QTextCursor::LineUnderCursor);
        selections.append(selection);
    }
    setExtraSelections(selections);
    moveCursor(QTextCursor::Start);
}

int TextDiffView::gutterWidth() const
{
    const QFontMetrics metrics(themeMonoFont(QStringLiteral("sm")));
    const int column = metrics.horizontalAdvance(QString(std::max(m_digits, 3), QLatin1Char('9')));
    const int padding = themeSpace(QStringLiteral("sm"));
    const int columns = m_twoColumns ? 2 : 1;
    return padding + columns * column + (columns - 1) * padding + padding + 1;
}

void TextDiffView::updateGutterWidth()
{
    setViewportMargins(gutterWidth(), 0, 0, 0);
    const QRect area = contentsRect();
    m_gutter->setGeometry(area.left(), area.top(), gutterWidth(), area.height());
}

void TextDiffView::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    const QRect area = contentsRect();
    m_gutter->setGeometry(area.left(), area.top(), gutterWidth(), area.height());
}

void TextDiffView::paintGutter(QPaintEvent *event)
{
    QPainter painter(m_gutter);
    painter.fillRect(event->rect(), themeColor(QStringLiteral("color.diff.gutterBg")));
    const int separator = m_gutter->width() - 1;
    painter.fillRect(QRect(separator, event->rect().top(), 1, event->rect().height()),
                     themeColor(QStringLiteral("color.line.subtle")));

    const QFont font = themeMonoFont(QStringLiteral("sm"));
    painter.setFont(font);
    painter.setPen(themeColor(QStringLiteral("color.text.muted")));
    const QFontMetrics metrics(font);
    const int padding = themeSpace(QStringLiteral("sm"));
    const int column = metrics.horizontalAdvance(QString(std::max(m_digits, 3), QLatin1Char('9')));
    const QPointF offset = contentOffset();

    for (QTextBlock block = firstVisibleBlock(); block.isValid(); block = block.next()) {
        const QRectF bounds = blockBoundingGeometry(block).translated(offset);
        if (bounds.top() > event->rect().bottom())
            break;
        if (!block.isVisible() || bounds.bottom() < event->rect().top())
            continue;
        const LineNumbers numbers = m_numbers.value(block.blockNumber());
        const QTextLayout *layout = block.layout();
        const int lineHeight = layout && layout->lineCount() > 0 ? int(layout->lineAt(0).height()) : metrics.height();
        const int top = int(bounds.top() + (layout && layout->lineCount() > 0 ? layout->lineAt(0).y() : 0));
        int left = padding;
        const auto draw = [&](int value) {
            if (value > 0)
                painter.drawText(QRect(left, top, column, lineHeight), Qt::AlignRight | Qt::AlignVCenter, QString::number(value));
            left += column + padding;
        };
        if (m_twoColumns)
            draw(numbers.before);
        draw(numbers.after);
    }
}

} // namespace gitease::ui
