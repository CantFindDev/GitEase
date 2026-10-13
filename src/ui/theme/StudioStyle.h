#pragma once

#include <QProxyStyle>

namespace gitease::ui {

// Fusion with its bevels and gradients taken out: flat, rounded controls painted from the theme's
// tokens, so every standard button, field, list, menu and tab reads like one modern design system
// on every platform (docs/ui/07 §0, decided 2026-09-29).
//
// Only the surfaces are repainted here; text, icons and layout stay Fusion's, so nothing moves.
// Every colour is read when painting, so a hot-reloaded theme shows at once.
class StudioStyle final : public QProxyStyle {
    Q_OBJECT
public:
    StudioStyle();

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter,
                       const QWidget *widget = nullptr) const override;
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget = nullptr) const override;
    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option,
                            QPainter *painter, const QWidget *widget = nullptr) const override;
    /// Text fields keep their words a little away from their edges.
    QRect subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget = nullptr) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size,
                           const QWidget *widget = nullptr) const override;
    int pixelMetric(PixelMetric metric, const QStyleOption *option = nullptr,
                    const QWidget *widget = nullptr) const override;
    int styleHint(StyleHint hint, const QStyleOption *option = nullptr, const QWidget *widget = nullptr,
                  QStyleHintReturn *returnData = nullptr) const override;
    /// A message box's picture is the capybara: calm for information, worried for a question or a
    /// warning, sad for a problem.
    QIcon standardIcon(StandardPixmap standardIcon, const QStyleOption *option = nullptr,
                       const QWidget *widget = nullptr) const override;
};

} // namespace gitease::ui
