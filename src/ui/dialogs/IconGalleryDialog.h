#pragma once

#include <QDialog>

class QLineEdit;
class QListWidget;

namespace gitease::ui {

// Every icon in the registry, with its logical name and what it is for, so the owner can see what
// exists before asking for one by name (docs/09). Debug builds reach it from Help -> Show the icons.
class IconGalleryDialog final : public QDialog {
    Q_OBJECT
public:
    explicit IconGalleryDialog(QWidget *parent = nullptr);

private:
    // Fills the list with the icons whose name or description matches what is typed.
    void refill();

    QLineEdit *m_query;
    QListWidget *m_list;
};

} // namespace gitease::ui
