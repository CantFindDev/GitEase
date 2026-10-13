#pragma once

#include <QColor>
#include <QWidget>

class QLineEdit;

namespace gitease::ui {

class ColorField;
class HueStrip;

/// Chooses any colour, in place and without a window of its own (the theme editor): a field of
/// every shade of one hue, a strip of the hues under it, and the colour written as #RRGGBB to type
/// or paste. Arrow keys move the mark in the field and along the strip.
class ColorPicker final : public QWidget {
    Q_OBJECT
public:
    explicit ColorPicker(QWidget *parent = nullptr);

    /// Shows `color` without saying it was edited.
    void setColor(const QColor &color);
    QColor color() const;

signals:
    /// The person chose another colour, by dragging, with the keys or by typing one.
    void colorEdited(const QColor &color);

private:
    /// Puts the field, the strip and (with `writeToo`) the written colour in step with what is chosen.
    void refresh(bool writeToo);
    /// Takes a colour the person chose and says so.
    void choose(qreal hue, qreal saturation, qreal value, bool writeToo);

    ColorField *m_field;
    HueStrip *m_hues;
    QLineEdit *m_written;
    // Kept apart from the colour itself: a grey has no hue and black no saturation, and the marks
    // must not jump home when a drag passes through one.
    qreal m_hue = 0;
    qreal m_saturation = 0;
    qreal m_value = 0;
};

} // namespace gitease::ui
