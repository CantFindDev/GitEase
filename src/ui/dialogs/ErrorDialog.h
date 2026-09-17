#pragma once

#include "core/errors/UserFacingError.h"

#include <QDialog>

namespace gitease::ui {

// Friendly error with a suggested action; raw git output stays in a collapsed "Details" area.
class ErrorDialog final : public QDialog {
    Q_OBJECT
public:
    ErrorDialog(const core::UserFacingError &error, QWidget *parent = nullptr);

    static void showError(const core::UserFacingError &error, QWidget *parent);
    // The searchable list of every known problem, starting with `query` (e.g. an error code).
    static void showErrorLibrary(const QString &query, QWidget *parent);
};

} // namespace gitease::ui
