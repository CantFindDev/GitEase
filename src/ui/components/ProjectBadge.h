#pragma once

#include "core/local/ProjectConfig.h"

#include <QPixmap>
#include <QRectF>
#include <QString>

class QPainter;

namespace gitease::ui {

/// The look shown for the project in folder `root`: what its .gitease/config.json chose, with the
/// folder's name and a colour from the name filling whatever it left empty.
core::ProjectConfig::ProjectLook shownProjectLook(const QString &root);

/// The project's own picture in folder `root`, read once per change of the file; null without one.
QPixmap projectPicture(const QString &root);

/// Draws a project's badge in `rect`: `picture` filling a rounded square when the look uses the
/// project's picture, the capybara its name always gets when it chose no icon, otherwise the square
/// in its colour holding its icon or initials.
void paintProjectBadge(QPainter &painter, const QRectF &rect, const core::ProjectConfig::ProjectLook &shown,
                       const QPixmap &picture = {});

/// The badge as a pixmap `side` logical pixels square at `devicePixelRatio`.
QPixmap projectBadgePixmap(const core::ProjectConfig::ProjectLook &shown, int side, qreal devicePixelRatio,
                           const QPixmap &picture = {});

/// A picture file cut to its middle square and made small enough to keep in the project, as PNG;
/// empty when `file` is not a picture.
QByteArray projectPictureFromFile(const QString &file);

} // namespace gitease::ui
