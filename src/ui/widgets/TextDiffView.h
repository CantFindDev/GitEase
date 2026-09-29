#pragma once

#include "core/model/FileDiff.h"

#include <QPlainTextEdit>

namespace gitease::ui {

// Read-only text diff: line numbers, +/- markers, and green/red line backgrounds that work
// in both light and dark mode.
class TextDiffView final : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit TextDiffView(QWidget *parent = nullptr);

    /// Shows `hunks` as changes; with `asFile`, as one file as it is: numbered lines, no colouring.
    void showHunks(const QList<core::DiffHunk> &hunks, bool asFile = false);
};

} // namespace gitease::ui
