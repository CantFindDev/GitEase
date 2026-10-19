#pragma once

#include "core/model/FileDiff.h"
#include "ui/widgets/SyntaxColours.h"

#include <QList>
#include <QPlainTextEdit>

namespace gitease::ui {

// Read-only text diff: line numbers on a solid gutter, +/- markers, and green/red line backgrounds
// that work in both light and dark mode.
class TextDiffView final : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit TextDiffView(QWidget *parent = nullptr);

    /// Shows `hunks` as changes; with `asFile`, as one file as it is: numbered lines, no change colours.
    /// The text is coloured as the language of a file named `fileName`, if it has one.
    void showHunks(const QList<core::DiffHunk> &hunks, bool asFile = false, const QString &fileName = {});

    /// Paints the numbers of the lines in view into the gutter widget.
    void paintGutter(QPaintEvent *event);
    /// The gutter's width for the numbers shown now: one column per side, or one for a whole file.
    int gutterWidth() const;
    /// What the numbers at `position` in the gutter mean ("Line 5 before · line 6 now"); empty off a line.
    QString gutterTip(const QPoint &position) const;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    /// Line numbers of one shown line before and after the change; 0 where that side has none.
    struct LineNumbers {
        int before = 0;
        int after = 0;
    };

    class Colours;

    /// The language colours of every line showHunks shows, in the same order; empty when the file has
    /// no language or is too big to colour without holding up the window.
    static QList<QList<SyntaxColours::Span>> colourLines(const QList<core::DiffHunk> &hunks, bool asFile,
                                                         const QString &fileName);
    void updateGutterWidth();

    QWidget *m_gutter;
    Colours *m_colours;
    QList<LineNumbers> m_numbers; ///< one per text block, in block order
    bool m_twoColumns = true;
    int m_digits = 1;
};

} // namespace gitease::ui
