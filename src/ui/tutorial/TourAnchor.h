#pragma once

#include <QList>
#include <QString>

class QWidget;

namespace gitease::ui {

/// Names `widget` for the tutorial (resources/tutorial/tour.json "anchor"), so a step can point at it.
void markTourAnchor(QWidget *widget, const QString &name);

/// The widget inside `within` named `name` that is on screen, or null.
QWidget *findTourAnchor(QWidget *within, const QString &name);

/// Every widget named `name` on screen inside `within`.
QList<QWidget *> findTourAnchors(QWidget *within, const QString &name);

/// The widget named `name` on screen inside `cover`, or else in a dialog or popup open over it.
QWidget *findTourAnchorOpen(QWidget *cover, const QString &name);

/// Tells the tutorial what `widget` holds when its text doesn't say (a choice made, the file shown);
/// empty when it holds nothing.
void setTourValue(QWidget *widget, const QString &value);

/// What `widget` holds for the tutorial: its tour value, or the text of a field.
QString tourValue(const QWidget *widget);

} // namespace gitease::ui
