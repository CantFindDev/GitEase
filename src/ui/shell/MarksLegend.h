#pragma once

#include <QWidget>

namespace gitease::ui {

class PopupPanel;

// "What the marks mean": every mark the timeline draws, painted by the same code as the rail, with
// its name and one line saying what it tells you (docs/ui/04 §9). Lives in a PopupPanel opened
// from the rail footer's ⓘ.
class MarksLegend final : public QWidget {
    Q_OBJECT
public:
    explicit MarksLegend(QWidget *parent = nullptr);

    /// Opens the legend under (or above) `anchor`; Esc or clicking elsewhere closes it.
    static void popup(QWidget *anchor);
};

} // namespace gitease::ui
