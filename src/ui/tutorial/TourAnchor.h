#pragma once

#include <QString>

class QWidget;

namespace gitease::ui {

/// Names `widget` for the tutorial (resources/tutorial/tour.json "anchor"), so a step can point at it.
void markTourAnchor(QWidget *widget, const QString &name);

/// The widget inside `within` named `name` that is on screen, or null.
QWidget *findTourAnchor(QWidget *within, const QString &name);

} // namespace gitease::ui
