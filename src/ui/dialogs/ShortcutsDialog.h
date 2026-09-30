#pragma once

#include <QDialog>

namespace gitease::ui {

/// Every keyboard shortcut, grouped by where it works, with its keys as chips (lazygit's "?").
/// Built from ui::Shortcuts, so the list can never disagree with what the keys do.
class ShortcutsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ShortcutsDialog(QWidget *parent = nullptr);
};

} // namespace gitease::ui
