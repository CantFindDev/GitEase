#pragma once

#include <QDialog>

namespace gitease::ui {

// "How GitEase works", the same guide the Help tab shows, reachable before any project is open
// (docs/07: the welcome screen has a way into it).
class GuideDialog final : public QDialog {
    Q_OBJECT
public:
    explicit GuideDialog(QWidget *parent = nullptr);
};

} // namespace gitease::ui
