#pragma once

#include <QString>
#include <QStringList>

namespace gitease::core {

/// One GitEase capybara: its colours, eyes, mouth and head item, each by the id that
/// resources/mascot/parts.json gives the part.
struct CapybaraLook {
    QString palette;
    QString eyes;
    QString mouth;
    QString item;

    bool operator==(const CapybaraLook &) const = default;
};

namespace Capybara {

/// The ids a capybara may be made of, one list per part.
struct Choices {
    QStringList palettes;
    QStringList eyes;
    QStringList mouths;
    QStringList items;
};

/// The capybara `seed` (an email, a name) always gets from `choices`: the same on every computer and
/// in every run, and whatever letter case the seed was typed in. Empty parts where a list is empty.
CapybaraLook lookFor(const QString &seed, const Choices &choices);

} // namespace Capybara
} // namespace gitease::core
