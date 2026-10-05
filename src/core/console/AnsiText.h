#pragma once

#include <QList>
#include <QString>

namespace gitease::core {

/// A run of console text in one colour, as git's coloured output paints it.
struct AnsiSpan {
    QString text;
    int color = -1;    ///< 0..7 (black, red, green, yellow, blue, magenta, cyan, white), -1 for the default
    bool bold = false;

    bool operator==(const AnsiSpan &) const = default;
};

/// `text` split at its colour codes (ESC [ … m). Bright colours count as their plain ones; every
/// other escape sequence is dropped, so nothing unreadable reaches the screen.
QList<AnsiSpan> parseAnsi(const QString &text);

} // namespace gitease::core
