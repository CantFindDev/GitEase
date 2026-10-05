#pragma once

#include "core/model/FileDiff.h"

#include <QList>
#include <QPlainTextEdit>

namespace gitease::ui {

// Read-only text diff: line numbers on a solid gutter, +/- markers, and green/red line backgrounds
// that work in both light and dark mode.
class TextDiffView final : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit TextDiffView(QWidget *parent = nullptr);

    /// Shows `hunks` as changes; with `asFile`, as one file as it is: numbered lines, no colouring.
    void showHunks(const QList<core::DiffHunk> &hunks, bool asFile = false);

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

    void updateGutterWidth();

    QWidget *m_gutter;
    QList<LineNumbers> m_numbers; ///< one per text block, in block order
    bool m_twoColumns = true;
    int m_digits = 1;
};

} // namespace gitease::ui
