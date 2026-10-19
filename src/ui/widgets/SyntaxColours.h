#pragma once

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/State>

#include <QList>
#include <QString>
#include <QTextCharFormat>

namespace gitease::ui {

/// Colouring code by language (docs/07): KSyntaxHighlighting's definitions decide what each piece of
/// a line is, the theme's `color.syntax.*` tokens decide its colour.
namespace SyntaxColours {

/// The language for a file named `fileName` (by its name and ending); invalid when there is none.
KSyntaxHighlighting::Definition definitionFor(const QString &fileName);
/// The colour token for a piece of kind `style`; empty for plain text, which keeps the text colour.
QString tokenFor(KSyntaxHighlighting::Theme::TextStyle style);
/// How a piece formatted as `format` looks, read from the current theme.
QTextCharFormat formatFor(const KSyntaxHighlighting::Format &format);

/// One coloured piece of a line.
struct Span {
    int start = 0;
    int length = 0;
    KSyntaxHighlighting::Format format;
};

/// Colours lines one by one, each continuing from the state a previous line ended in.
class LineColourer final : public KSyntaxHighlighting::AbstractHighlighter {
public:
    explicit LineColourer(const KSyntaxHighlighting::Definition &definition);

    /// The coloured pieces of `line`; `state` is the state before it and becomes the one after.
    QList<Span> colour(const QString &line, KSyntaxHighlighting::State &state);

protected:
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

private:
    QList<Span> m_spans;
};

} // namespace SyntaxColours

} // namespace gitease::ui
