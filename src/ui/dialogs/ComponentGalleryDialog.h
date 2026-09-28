#pragma once

#include <QDialog>

namespace gitease::ui {

// Debug builds only: every Studio component in every state, on the current theme, so the design
// system itself can be judged by eye and screenshotted (docs/ui/07 §8).
class ComponentGalleryDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ComponentGalleryDialog(QWidget *parent = nullptr);
};

} // namespace gitease::ui
