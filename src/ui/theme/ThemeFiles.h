#pragma once

#include <QList>
#include <QString>

namespace gitease::ui {

/// A theme somebody added from a file, as Settings lists it.
struct InstalledTheme {
    QString id;   ///< the file's own name without its ending; what the settings remember
    QString name; ///< the theme's "_name", or the id when it has none
    QString path;

    bool operator==(const InstalledTheme &) const = default;
};

/// The themes people add from files and hand to each other (Settings → Look): each is one
/// `.giteasetheme` file in <app data>/themes, read by Theme::loadFile. `folder` is that place
/// unless a test names another.
namespace ThemeFiles {

/// The ending of a theme saved as a file.
QString suffix();
/// Where added themes are kept.
QString folder();
/// Every theme in `folder` that can be used, by name.
QList<InstalledTheme> installed(const QString &folder = ThemeFiles::folder());
/// Where the theme `id` is kept, or empty when there is none.
QString pathOf(const QString &id, const QString &folder = ThemeFiles::folder());
/// Copies the theme file at `source` into `folder` and answers its id; a theme of the same name
/// is replaced. Empty, with `complaint` saying what is wrong with the file, when it can't be used.
QString add(const QString &source, QString *complaint = nullptr, const QString &folder = ThemeFiles::folder());
/// Takes the theme `id` out of `folder`; the file somebody was given is theirs to keep.
bool remove(const QString &id, const QString &folder = ThemeFiles::folder());
/// The id a theme called `name` is kept under: what a file name can hold on every disk, never empty.
QString idOf(const QString &name);
/// Keeps `json` (a theme the editor made) in `folder` as the theme called `name` and answers its
/// id; a theme of the same id is replaced. Empty when it can't be written.
QString save(const QString &name, const QByteArray &json, const QString &folder = ThemeFiles::folder());
/// A file name for a theme called `name`.
QString fileName(const QString &name);

} // namespace ThemeFiles
} // namespace gitease::ui
