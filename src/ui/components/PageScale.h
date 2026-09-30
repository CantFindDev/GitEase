#pragma once

#include <QFont>
#include <QSize>
#include <QString>

namespace gitease::ui {

/// How much a page that fills the whole window (Projects, Getting ready) grows with it: 1 at the
/// size it was drawn for (`designSize`, logical pixels), up to 1.3 on a big screen, never below 1.
/// The smaller of the two directions decides, so nothing grows out of the window.
double pageScale(const QSize &available, const QSize &designSize);

/// `themeFont(token)` grown by `scale`, so type keeps its steps while the whole page grows.
QFont scaledFont(const QString &token, double scale, bool bold = false);

/// A length in logical pixels grown by `scale`, rounded.
int scaled(int pixels, double scale);

} // namespace gitease::ui
