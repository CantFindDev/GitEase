#include "ui/tutorial/TourAnchor.h"

#include <QVariant>
#include <QWidget>

namespace gitease::ui {
namespace {

/// The property a named widget carries.
constexpr const char *kAnchorProperty = "giteaseTourAnchor";

} // namespace

void markTourAnchor(QWidget *widget, const QString &name)
{
    if (widget)
        widget->setProperty(kAnchorProperty, name);
}

QWidget *findTourAnchor(QWidget *within, const QString &name)
{
    if (!within || name.isEmpty())
        return nullptr;
    if (within->property(kAnchorProperty).toString() == name && within->isVisible())
        return within;
    const QList<QWidget *> children = within->findChildren<QWidget *>();
    for (QWidget *child : children) {
        if (child->property(kAnchorProperty).toString() == name && child->isVisible() && !child->size().isEmpty())
            return child;
    }
    return nullptr;
}

} // namespace gitease::ui
