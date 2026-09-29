#include "ui/widgets/TextDiffView.h"
#include "ui/theme/Theme.h"

#include <QTextBlock>

namespace gitease::ui {
namespace {

QString number(int value)
{
    return value > 0 ? QString::number(value).rightJustified(5) : QString(5, QLatin1Char(' '));
}

} // namespace

TextDiffView::TextDiffView(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setFont(themeMonoFont(QStringLiteral("md")));
    setLineWrapMode(QPlainTextEdit::WidgetWidth); // writers work with long paragraphs
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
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

    for (const core::DiffHunk &hunk : hunks) {
        if (!lines.isEmpty() || hunk.oldStart > 1 || hunk.newStart > 1) {
            highlights.append({int(lines.size()), QColor(), true});
            lines.append(hunk.header.isEmpty() ? QStringLiteral("  ⋯") : QStringLiteral("  ⋯  %1").arg(hunk.header));
        }
        for (const core::DiffLine &line : hunk.lines) {
            if (asFile) {
                lines.append(QStringLiteral("%1  %2").arg(number(std::max(line.newNumber, line.oldNumber)), line.text));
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
            lines.append(QStringLiteral("%1 %2  %3 %4").arg(number(line.oldNumber), number(line.newNumber), marker, line.text));
        }
    }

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

} // namespace gitease::ui
