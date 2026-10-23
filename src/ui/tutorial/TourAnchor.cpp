#include "ui/tutorial/TourAnchor.h"

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QVariant>
#include <QWidget>

namespace gitease::ui {
namespace {

/// The property a named widget carries.
constexpr const char *kAnchorProperty = "giteaseTourAnchor";
/// The property holding what a widget holds for the tutorial.
constexpr const char *kValueProperty = "giteaseTourValue";

/// Whether `widget` is named `name` and on screen.
bool showsAnchor(const QWidget *widget, const QString &name)
{
    return widget->property(kAnchorProperty).toString() == name && widget->isVisible() && !widget->size().isEmpty();
}

} // namespace

void markTourAnchor(QWidget *widget, const QString &name)
{
    if (widget)
        widget->setProperty(kAnchorProperty, name);
}

QWidget *findTourAnchor(QWidget *within, const QString &name)
{
    const QList<QWidget *> found = findTourAnchors(within, name);
    return found.isEmpty() ? nullptr : found.first();
}

QList<QWidget *> findTourAnchors(QWidget *within, const QString &name)
{
    QList<QWidget *> found;
    if (!within || name.isEmpty())
        return found;
    if (showsAnchor(within, name))
        found.append(within);
    const QList<QWidget *> children = within->findChildren<QWidget *>();
    for (QWidget *child : children) {
        if (showsAnchor(child, name))
            found.append(child);
    }
    return found;
}

QWidget *findTourAnchorOpen(QWidget *cover, const QString &name)
{
    if (QWidget *inside = findTourAnchor(cover, name))
        return inside;
    if (!cover)
        return nullptr;
    // Dialogs and popups opened over the window: their own windows, owned by it.
    QWidget *window = cover->window();
    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (top == window || !top->isVisible() || !(top->isModal() || top->windowType() == Qt::Popup || top->windowType() == Qt::Dialog
                                                     || top->windowType() == Qt::Tool))
            continue;
        if (QWidget *found = findTourAnchor(top, name))
            return found;
    }
    return nullptr;
}

void setTourValue(QWidget *widget, const QString &value)
{
    if (widget)
        widget->setProperty(kValueProperty, value);
}

QString tourValue(const QWidget *widget)
{
    if (!widget)
        return {};
    const QVariant value = widget->property(kValueProperty);
    if (value.isValid())
        return value.toString();
    // A list whose first entry means "none" ("No convention"): what was chosen past it.
    if (const auto *choice = qobject_cast<const QComboBox *>(widget))
        return choice->currentIndex() > 0 ? choice->currentText() : QString();
    if (const auto *line = qobject_cast<const QLineEdit *>(widget))
        return line->text().trimmed();
    if (const auto *plain = qobject_cast<const QPlainTextEdit *>(widget))
        return plain->toPlainText().trimmed();
    if (const auto *rich = qobject_cast<const QTextEdit *>(widget))
        return rich->toPlainText().trimmed();
    return {};
}

} // namespace gitease::ui
