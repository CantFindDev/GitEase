#pragma once

#include <KSyntaxHighlighting/SyntaxHighlighter>

#include <QPlainTextEdit>

namespace gitease::ui {

/// Colours a text file by its language (docs/07, In-house editor), through SyntaxColours.
class SyntaxHighlighter final : public KSyntaxHighlighting::SyntaxHighlighter {
    Q_OBJECT
public:
    /// Colours `document` as the language of a file named `fileName`; plain when there is none.
    SyntaxHighlighter(QTextDocument *document, const QString &fileName);

protected:
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;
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
