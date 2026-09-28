#pragma once

#include <QWidget>

class QTimer;
class QVariantAnimation;

namespace gitease::ui {

// A small turning arc that says "working on it", in the colour of the text around it. With
// animations off it is a still "…" instead, so nothing moves (docs/ui/08 §6).
class InlineSpinner final : public QWidget {
    Q_OBJECT
public:
    // `side` is the size in pixels (10 inline in a tab, 16 elsewhere).
    explicit InlineSpinner(int side = 16, QWidget *parent = nullptr);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    QTimer *m_timer;
    int m_side;
    int m_angle = 0;
};

// A 2-pixel line across the top of a pane or tab showing that an operation is running (docs/ui/07
// §6). Determinate when the operation reports progress, otherwise a sweeping segment; with
// animations off the sweep is a still segment.
class ProgressLine final : public QWidget {
    Q_OBJECT
public:
    explicit ProgressLine(QWidget *parent = nullptr);

    // A fraction from 0 to 1, or a negative number for "working, amount unknown".
    void setProgress(double fraction);
    // Hides the line and stops any sweep.
    void stop();

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVariantAnimation *m_sweep;
    double m_fraction = -1.0;
    double m_sweepAt = 0.0;
};

} // namespace gitease::ui
