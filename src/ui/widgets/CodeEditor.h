#pragma once

#include "core/preview/TextEditing.h"

#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

namespace gitease::ui {

/// Colours a text file by kind (docs/07, In-house editor): comments, strings, numbers, keywords,
/// headings and keys. Deliberately simple: no language server, no parsing beyond one line, except
/// block comments.
class SyntaxHighlighter final : public QSyntaxHighlighter {
    Q_OBJECT
public:
    SyntaxHighlighter(QTextDocument *document, core::Syntax syntax);

protected:
    void highlightBlock(const QString &text) override;

private:
    /// One pattern and the colour token its matches get.
    struct Rule {
        QRegularExpression pattern;
        QString token;
    };

    /// The format for colour `token`, read from the theme each time so a theme change shows.
    static QTextCharFormat format(const QString &token);

    core::Syntax m_syntax;
    QList<Rule> m_rules;
    QRegularExpression m_blockStart; ///< empty when the syntax has no block comments
    QRegularExpression m_blockEnd;
};

/// A plain-text editor with line numbers in a gutter, for the built-in editor.
class CodeEditor final : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit CodeEditor(QWidget *parent = nullptr);

    /// The gutter's width for the current number of lines.
    int gutterWidth() const;
    /// Draws the line numbers of the visible lines; called by the gutter.
    void paintGutter(QPaintEvent *event);
    /// Marks every case-insensitive match of `wanted` and keeps marking them as the text changes;
    /// empty clears the marks. Returns how many there are.
    int setFindText(const QString &wanted);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateGutterWidth();
    /// Recomputes the match marks for the current find text; returns how many there are.
    int markMatches();

    QWidget *m_gutter;
    QString m_findText;
};

} // namespace gitease::ui
