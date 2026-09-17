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

    void showHunks(const QList<core::DiffHunk> &hunks);
};

} // namespace gitease::ui
