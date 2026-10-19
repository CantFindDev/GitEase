#include "ui/widgets/CodeEditor.h"

#include "ui/theme/Theme.h"
#include "ui/widgets/SyntaxColours.h"

#include <QPainter>
#include <QTextBlock>

namespace gitease::ui {
namespace {

/// The strip left of the text that shows line numbers.
class Gutter final : public QWidget {
public:
    explicit Gutter(CodeEditor *editor)
        : QWidget(editor)
        , m_editor(editor)
    {
    }

    QSize sizeHint() const override { return {m_editor->gutterWidth(), 0}; }

protected:
    void paintEvent(QPaintEvent *event) override { m_editor->paintGutter(event); }

private:
    CodeEditor *m_editor;
};

} // namespace

SyntaxHighlighter::SyntaxHighlighter(QTextDocument *document, const QString &fileName)
    : KSyntaxHighlighting::SyntaxHighlighter(document)
{
    setDefinition(SyntaxColours::definitionFor(fileName));
    connect(&Theme::instance(), &Theme::changed, this, &QSyntaxHighlighter::rehighlight);
}

void SyntaxHighlighter::applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format)
{
    if (length > 0)
        setFormat(offset, length, SyntaxColours::formatFor(format));
}

CodeEditor::CodeEditor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_gutter(new Gutter(this))
{
    setFont(themeMonoFont(QStringLiteral("md")));
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &CodeEditor::updateGutterWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &rect, int dy) {
        if (dy)
            m_gutter->scroll(0, dy);
        else
            m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, m_gutter, QOverload<>::of(&QWidget::update));
    connect(document(), &QTextDocument::contentsChanged, this, [this] {
        if (!m_findText.isEmpty())
            markMatches();
    });
    updateGutterWidth();
}

int CodeEditor::setFindText(const QString &wanted)
{
    m_findText = wanted;
    return markMatches();
}

int CodeEditor::markMatches()
{
    QList<QTextEdit::ExtraSelection> marks;
    if (!m_findText.isEmpty()) {
        QTextCharFormat look;
        look.setBackground(themeColor(QStringLiteral("color.syntax.findMatch")));
        QTextCursor found = document()->find(m_findText, 0);
        while (!found.isNull()) {
            marks.append({found, look});
            found = document()->find(m_findText, found);
        }
    }
    setExtraSelections(marks);
    return int(marks.size());
}

int CodeEditor::gutterWidth() const
{
    const int digits = std::max(3, int(QString::number(std::max(1, blockCount())).size()));
    return themeSpace(QStringLiteral("md")) * 2 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void CodeEditor::updateGutterWidth()
{
    setViewportMargins(gutterWidth(), 0, 0, 0);
    const QRect area = contentsRect();
    m_gutter->setGeometry(area.left(), area.top(), gutterWidth(), area.height());
}

void CodeEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateGutterWidth();
}

void CodeEditor::paintGutter(QPaintEvent *event)
{
    QPainter painter(m_gutter);
    painter.fillRect(event->rect(), themeColor(QStringLiteral("color.diff.gutterBg")));
    painter.setFont(font());
    const int current = textCursor().blockNumber();
    const int right = m_gutter->width() - themeSpace(QStringLiteral("md"));
    QTextBlock block = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    while (block.isValid() && top <= event->rect().bottom()) {
        const int height = qRound(blockBoundingRect(block).height());
        if (block.isVisible() && top + height >= event->rect().top()) {
            painter.setPen(themeColor(block.blockNumber() == current ? QStringLiteral("color.text.primary")
                                                                     : QStringLiteral("color.text.muted")));
            painter.drawText(0, top, right, height, Qt::AlignRight | Qt::AlignVCenter, QString::number(block.blockNumber() + 1));
        }
        block = block.next();
        top += height;
    }
}

} // namespace gitease::ui
