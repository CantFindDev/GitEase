#pragma once

#include "core/model/CapybaraLook.h"

#include <QImage>
#include <QPixmap>

namespace gitease::ui {

/// The faces of the GitEase capybara the app shows (Logo/BRAND-GUIDELINES.md, section 8). Crying and
/// Angry are left out on purpose: nothing is ever lost, so the mascot never says otherwise.
enum class MascotFace { Calm, Happy, Joy, Party, Wink, Sparkle, Love, Surprised, Worried, Sad };

/// The capybara with `face`, `size` logical pixels square, drawn from resources/mascot/<face>.svg.
/// A face whose file is missing comes back magenta, like a missing icon.
QPixmap mascotPixmap(MascotFace face, int size);

/// The capybara at the theme's size `sizeToken` ("md" beside a message, "lg" on an empty screen).
QPixmap themeMascot(MascotFace face, const QString &sizeToken = QStringLiteral("lg"));

/// The tutorial's capybara for step `stepId` at the theme's size `sizeToken`: the one place a step finds its
/// picture, resources/mascot/tutorial/capybara_<stepId>.svg (docs/capybara_expressions.md). While that
/// file is missing it is the face named `fallbackFace` ("happy", "wink", ...; Wink when unknown), so new
/// pictures can be dropped in without a code change.
QPixmap tutorialMascot(const QString &stepId, const QString &fallbackFace, const QString &sizeToken = QStringLiteral("sm"));

/// The file tutorialMascot() draws for step `stepId`, whether or not it exists.
QString tutorialMascotFile(const QString &stepId);

/// The parts a capybara is put together from.
enum class CapybaraPart { Palette, Eyes, Mouth, Item };

/// Every id `part` can be, in the order resources/mascot/parts.json lists them.
QStringList capybaraChoices(CapybaraPart part);
/// `look`'s id for `part`, and `look` with that part changed to `id`.
QString capybaraPartOf(const core::CapybaraLook &look, CapybaraPart part);
core::CapybaraLook withCapybaraPart(core::CapybaraLook look, CapybaraPart part, const QString &id);

/// The cheerful capybara `seed` (an email, a name) always gets: what a person or a project is shown
/// as until they choose a picture.
core::CapybaraLook capybaraFor(const QString &seed);
/// A cheerful capybara made by chance, different each time.
core::CapybaraLook randomCapybara();

/// The capybara `look` on its square tile, `pixels` real pixels wide. Magenta without parts.json.
QImage capybaraImage(const core::CapybaraLook &look, int pixels, bool closeUp = false);
/// The same as a picture `side` logical pixels wide, kept once drawn. A small one is drawn closer up,
/// so the face still reads.
QPixmap capybaraPixmap(const core::CapybaraLook &look, int side);

} // namespace gitease::ui
