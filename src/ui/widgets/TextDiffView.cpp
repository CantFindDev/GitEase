#include "ui/widgets/TextDiffView.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/SyntaxColours.h"

#include "core/i18n/Localization.h"

#include <QLocale>
#include <QHelpEvent>
#include <QPaintEvent>
#include <QToolTip>
#include <QPainter>
#include <QSyntaxHighlighter>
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

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            const QString tip = m_view->gutterTip(help->pos());
            QToolTip::showText(help->globalPos(), tip.isEmpty() ? core::L(QStringLiteral("diffView.gutterHint")) : tip, this);
            return true;
        }
        return QWidget::event(event);
    }

private:
    TextDiffView *m_view;
};

} // namespace

/// Gives every shown line the language colours worked out for it in showHunks.
class TextDiffView::Colours final : public QSyntaxHighlighter {
public:
    explicit Colours(QTextDocument *document)
        : QSyntaxHighlighter(document)
    {
    }

    /// The coloured pieces of every shown line, in block order; each line's text starts `shift`
    /// characters in, after its +/- marker.
    void setLines(QList<QList<SyntaxColours::Span>> lines, int shift)
    {
        m_lines = std::move(lines);
        m_shift = shift;
    }

protected:
    void highlightBlock(const QString &text) override
    {
        const int line = currentBlock().blockNumber();
        if (line >= m_lines.size())
            return;
        for (const SyntaxColours::Span &span : m_lines.at(line)) {
            const int start = m_shift + span.start;
            if (start < text.size())
                setFormat(start, std::min(span.length, int(text.size()) - start), SyntaxColours::formatFor(span.format));
        }
    }

private:
    QList<QList<SyntaxColours::Span>> m_lines;
    int m_shift = 0;
};

TextDiffView::TextDiffView(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_gutter(new DiffGutter(this))
    , m_colours(new Colours(document()))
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
        m_colours->rehighlight();
    });
    updateGutterWidth();
}

namespace {

/// The most characters of one line the viewer lays out. Unity and other tools write lines of millions
/// of characters (a font atlas, baked data); laying one out froze the window for minutes.
constexpr qsizetype kMaxShownLineLength = 2000;

/// Above this many characters in all, changes are shown without language colours, which would hold
/// up the window.
constexpr qsizetype kMaxColouredCharacters = 4 * 1024 * 1024;

/// `text` as the viewer shows it: a very long line cut to its start, saying how much more there is.
QString shownLine(const QString &text)
{
    if (text.size() <= kMaxShownLineLength)
        return text;
    return text.left(kMaxShownLineLength) + QStringLiteral(" … ")
        + core::L(QStringLiteral("preview.lineCut"), {{QStringLiteral("count"), QLocale().toString(text.size() - kMaxShownLineLength)}});
}

} // namespace

void TextDiffView::showHunks(const QList<core::DiffHunk> &hunks, bool asFile, const QString &fileName)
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
                lines.append(shownLine(line.text));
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
            lines.append(marker + QStringLiteral(" ") + shownLine(line.text));
        }
    }
    m_digits = int(QString::number(std::max(highest, 1)).size());
    updateGutterWidth();

    m_colours->setLines(colourLines(hunks, asFile, fileName), asFile ? 0 : 2);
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

QList<QList<SyntaxColours::Span>> TextDiffView::colourLines(const QList<core::DiffHunk> &hunks, bool asFile, const QString &fileName)
{
    const KSyntaxHighlighting::Definition language = SyntaxColours::definitionFor(fileName);
    if (!language.isValid())
        return {};
    qsizetype characters = 0;
    for (const core::DiffHunk &hunk : hunks) {
        for (const core::DiffLine &line : hunk.lines)
            characters += std::min(line.text.size(), kMaxShownLineLength);
    }
    if (characters > kMaxColouredCharacters)
        return {};

    // Removed lines carry on from the file as it was, added ones from the file as it is now. Each hunk
    // starts afresh: the lines between hunks aren't shown, so the state they left is unknown.
    SyntaxColours::LineColourer colourer(language);
    QList<QList<SyntaxColours::Span>> coloured;
    for (const core::DiffHunk &hunk : hunks) {
        if (!coloured.isEmpty() || hunk.oldStart > 1 || hunk.newStart > 1)
            coloured.append(QList<SyntaxColours::Span>()); // the "⋯" line between hunks
        KSyntaxHighlighting::State before;
        KSyntaxHighlighting::State now;
        for (const core::DiffLine &line : hunk.lines) {
            const QString text = line.text.left(kMaxShownLineLength);
            if (asFile || line.type == core::DiffLine::Type::Added) {
                coloured.append(colourer.colour(text, now));
            } else if (line.type == core::DiffLine::Type::Removed) {
                coloured.append(colourer.colour(text, before));
            } else {
                coloured.append(colourer.colour(text, now));
                before = now;
            }
        }
    }
    return coloured;
}

int TextDiffView::gutterWidth() const
{
    const QFontMetrics metrics(themeMonoFont(QStringLiteral("sm")));
    const int column = metrics.horizontalAdvance(QString(std::max(m_digits, 3), QLatin1Char('9')));
    const int padding = themeSpace(QStringLiteral("sm"));
    const int columns = m_twoColumns ? 2 : 1;
    return padding + columns * column + (columns - 1) * padding + padding + 1;
}

QString TextDiffView::gutterTip(const QPoint &position) const
{
    const QPointF offset = contentOffset();
    for (QTextBlock block = firstVisibleBlock(); block.isValid(); block = block.next()) {
        const QRectF bounds = blockBoundingGeometry(block).translated(offset);
        if (bounds.top() > position.y())
            break;
        if (!block.isVisible() || bounds.bottom() < position.y())
            continue;
        const LineNumbers numbers = m_numbers.value(block.blockNumber());
        if (!m_twoColumns)
            return numbers.after > 0 ? core::L(QStringLiteral("diffView.lineOnly"), {{QStringLiteral("line"), numbers.after}}) : QString();
        if (numbers.before > 0 && numbers.after > 0)
            return core::L(QStringLiteral("diffView.lineBoth"),
                           {{QStringLiteral("before"), numbers.before}, {QStringLiteral("now"), numbers.after}});
        if (numbers.before > 0)
            return core::L(QStringLiteral("diffView.lineRemoved"), {{QStringLiteral("before"), numbers.before}});
        if (numbers.after > 0)
            return core::L(QStringLiteral("diffView.lineAdded"), {{QStringLiteral("now"), numbers.after}});
        return {};
    }
    return {};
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
    const QFontMetrics metrics(font);
    const int padding = themeSpace(QStringLiteral("sm"));
    const int column = metrics.horizontalAdvance(QString(std::max(m_digits, 3), QLatin1Char('9')));
    const QPointF offset = contentOffset();
    const QColor muted = themeColor(QStringLiteral("color.text.muted"));
    const QColor added = themeColor(QStringLiteral("color.state.added"));
    const QColor removed = themeColor(QStringLiteral("color.state.deleted"));
    const auto tint = [](QColor color) {
        color.setAlphaF(0.16f);
        return color;
    };
    const int divider = padding + column + padding / 2;
    if (m_twoColumns)
        painter.fillRect(QRect(divider, event->rect().top(), 1, event->rect().height()), themeColor(QStringLiteral("color.line.subtle")));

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
        const bool isRemoved = m_twoColumns && numbers.before > 0 && numbers.after == 0;
        const bool isAdded = m_twoColumns && numbers.after > 0 && numbers.before == 0;
        if (isRemoved || isAdded)
            painter.fillRect(QRect(0, int(bounds.top()), separator, int(bounds.height())), tint(isRemoved ? removed : added));
        int left = padding;
        const auto draw = [&](int value, const QColor &ink) {
            if (value > 0) {
                painter.setPen(ink);
                painter.drawText(QRect(left, top, column, lineHeight), Qt::AlignRight | Qt::AlignVCenter, QString::number(value));
            }
            left += column + padding;
        };
        if (m_twoColumns)
            draw(numbers.before, isRemoved ? removed : muted);
        draw(numbers.after, isAdded ? added : muted);
    }
}

} // namespace gitease::ui
