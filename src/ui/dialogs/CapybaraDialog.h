#pragma once

#include "ui/theme/Mascot.h"

#include <QDialog>
#include <QList>

class QAbstractButton;
class QLabel;
class QVBoxLayout;

namespace gitease::ui {

/// "Make a capybara": the capybara big, and under it one row of choices each for its colours, eyes,
/// mouth and what it wears on its head, every choice shown on the capybara as it is now. Surprise me
/// makes one by chance. Nothing is kept until the caller takes picture().
class CapybaraDialog final : public QDialog {
public:
    explicit CapybaraDialog(const core::CapybaraLook &start, QWidget *parent = nullptr);

    core::CapybaraLook look() const { return m_look; }
    /// The capybara as made, `pixels` real pixels square.
    QPixmap picture(int pixels) const;

private:
    /// Adds the row of choices for `part` under its heading `labelKey`.
    void addRow(QVBoxLayout *into, CapybaraPart part, const QString &labelKey);
    /// Redraws the big capybara and every choice for the look as it is now.
    void refresh();
    /// The capybara with `look`, `side` logical pixels wide, cut to the shape of a profile picture.
    QPixmap shaped(const core::CapybaraLook &look, int side) const;

    /// One choice: the part it changes, the id it sets, and its button.
    struct Choice {
        CapybaraPart part;
        QString id;
        QAbstractButton *button;
    };

    core::CapybaraLook m_look;
    QLabel *m_preview;
    QList<Choice> m_choices;
};

} // namespace gitease::ui
