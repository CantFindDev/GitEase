#include "ui/widgets/CodeEditor.h"

#include "ui/theme/Theme.h"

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

/// `words` as one alternation that only matches whole words.
QRegularExpression wordsPattern(const char *words)
{
    return QRegularExpression(QStringLiteral("\\b(?:") + QString::fromLatin1(words).replace(QLatin1Char(' '), QLatin1Char('|'))
                              + QStringLiteral(")\\b"));
}

} // namespace

SyntaxHighlighter::SyntaxHighlighter(QTextDocument *document, core::Syntax syntax)
    : QSyntaxHighlighter(document)
    , m_syntax(syntax)
{
    using core::Syntax;
    const QRegularExpression number(QStringLiteral("\\b(?:0x[0-9A-Fa-f]+|\\d+(?:\\.\\d+)?)\\b"));
    const QRegularExpression doubleQuoted(QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\""));
    const QRegularExpression singleQuoted(QStringLiteral("'(?:[^'\\\\]|\\\\.)*'"));
    const QString keyword = QStringLiteral("color.syntax.keyword");
    const QString string = QStringLiteral("color.syntax.string");
    const QString comment = QStringLiteral("color.syntax.comment");
    const QString numberToken = QStringLiteral("color.syntax.number");
    const QString heading = QStringLiteral("color.syntax.heading");
    const QString key = QStringLiteral("color.syntax.key");

    switch (syntax) {
    case Syntax::CLike:
        m_rules = {{wordsPattern("if else for while do switch case break continue return class struct enum namespace public private "
                                 "protected static const constexpr virtual override void int float double bool char auto var let "
                                 "function new delete true false null nullptr this import export from using template typename "
                                 "interface extends implements fn pub mut impl match async await try catch throw finally"),
                    keyword},
                   {number, numberToken}, {doubleQuoted, string}, {singleQuoted, string},
                   {QRegularExpression(QStringLiteral("^\\s*#\\s*\\w+")), keyword},
                   {QRegularExpression(QStringLiteral("//.*$")), comment}};
        m_blockStart = QRegularExpression(QStringLiteral("/\\*"));
        m_blockEnd = QRegularExpression(QStringLiteral("\\*/"));
        break;
    case Syntax::Python:
        m_rules = {{wordsPattern("def class if elif else for while return import from as with try except finally raise pass break "
                                 "continue lambda yield True False None and or not in is func var extends signal export onready"),
                    keyword},
                   {number, numberToken}, {doubleQuoted, string}, {singleQuoted, string},
                   {QRegularExpression(QStringLiteral("#.*$")), comment}};
        break;
    case Syntax::Shell:
        m_rules = {{wordsPattern("if then else elif fi for while do done case esac function return in export local echo"), keyword},
                   {QRegularExpression(QStringLiteral("\\$\\{?\\w+\\}?")), key},
                   {doubleQuoted, string}, {singleQuoted, string},
                   {QRegularExpression(QStringLiteral("(?:^|\\s)#.*$")), comment}};
        break;
    case Syntax::Json:
        m_rules = {{number, numberToken}, {wordsPattern("true false null"), keyword}, {doubleQuoted, string},
                   {QRegularExpression(QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\"(?=\\s*:)")), key}};
        break;
    case Syntax::Markdown:
        m_rules = {{QRegularExpression(QStringLiteral("^#{1,6}\\s.*$")), heading},
                   {QRegularExpression(QStringLiteral("`[^`]+`")), string},
                   {QRegularExpression(QStringLiteral("\\[[^\\]]*\\]\\([^)]*\\)")), key},
                   {QRegularExpression(QStringLiteral("^\\s*(?:[-*+]|\\d+\\.)\\s")), keyword}};
        break;
    case Syntax::Ini:
        m_rules = {{QRegularExpression(QStringLiteral("^\\s*\\[[^\\]]*\\]")), heading},
                   {QRegularExpression(QStringLiteral("^\\s*[\\w.\\-/]+(?=\\s*=)")), key},
                   {number, numberToken}, {doubleQuoted, string},
                   {QRegularExpression(QStringLiteral("^\\s*[;#].*$")), comment}};
        break;
    case Syntax::Yaml:
        m_rules = {{QRegularExpression(QStringLiteral("^\\s*-?\\s*[\\w.\\-\"']+(?=\\s*:)")), key},
                   {number, numberToken}, {wordsPattern("true false null yes no"), keyword},
                   {doubleQuoted, string}, {singleQuoted, string},
                   {QRegularExpression(QStringLiteral("(?:^|\\s)#.*$")), comment}};
        break;
    case Syntax::Xml:
        m_rules = {{QRegularExpression(QStringLiteral("</?[\\w:.\\-]+")), keyword},
                   {QRegularExpression(QStringLiteral("\\b[\\w:.\\-]+(?==)")), key},
                   {doubleQuoted, string}, {singleQuoted, string}};
        m_blockStart = QRegularExpression(QStringLiteral("<!--"));
        m_blockEnd = QRegularExpression(QStringLiteral("-->"));
        break;
    case Syntax::Lua:
        m_rules = {{wordsPattern("and break do else elseif end false for function goto if in local nil not or repeat return then "
                                 "true until while"),
                    keyword},
                   {number, numberToken}, {doubleQuoted, string}, {singleQuoted, string},
                   {QRegularExpression(QStringLiteral("--.*$")), comment}};
        break;
    case Syntax::Plain:
        break;
    }
    connect(&Theme::instance(), &Theme::changed, this, &QSyntaxHighlighter::rehighlight);
}

QTextCharFormat SyntaxHighlighter::format(const QString &token)
{
    QTextCharFormat chosen;
    chosen.setForeground(themeColor(token));
    if (token == QLatin1StringView("color.syntax.heading"))
        chosen.setFontWeight(QFont::Bold);
    if (token == QLatin1StringView("color.syntax.comment"))
        chosen.setFontItalic(true);
    return chosen;
}

void SyntaxHighlighter::highlightBlock(const QString &text)
{
    for (const Rule &rule : std::as_const(m_rules)) {
        const QTextCharFormat chosen = format(rule.token);
        for (auto match = rule.pattern.globalMatch(text); match.hasNext();) {
            const QRegularExpressionMatch found = match.next();
            setFormat(int(found.capturedStart()), int(found.capturedLength()), chosen);
        }
    }

    setCurrentBlockState(0);
    if (m_blockStart.pattern().isEmpty())
        return;
    const QTextCharFormat commentFormat = format(QStringLiteral("color.syntax.comment"));
    qsizetype start = 0;
    qsizetype searchFrom = 0;
    if (previousBlockState() != 1) {
        const QRegularExpressionMatch opening = m_blockStart.match(text);
        start = opening.hasMatch() ? opening.capturedStart() : -1;
        searchFrom = opening.capturedEnd();
    }
    while (start >= 0) {
        const QRegularExpressionMatch end = m_blockEnd.match(text, searchFrom);
        const qsizetype length = end.hasMatch() ? end.capturedEnd() - start : text.size() - start;
        if (!end.hasMatch())
            setCurrentBlockState(1);
        setFormat(int(start), int(length), commentFormat);
        const QRegularExpressionMatch next = m_blockStart.match(text, start + length);
        start = next.hasMatch() ? next.capturedStart() : -1;
        searchFrom = next.capturedEnd();
    }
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
