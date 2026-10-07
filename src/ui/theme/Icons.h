#pragma once

#include <QColor>
#include <QHash>
#include <QIcon>
#include <QJsonObject>
#include <QObject>
#include <QStringList>

class QFileSystemWatcher;

namespace gitease::ui {

// Every icon GitEase draws, read from resources/icons/ so one can be swapped by dropping in a new
// SVG (docs/09). The code asks for a logical name ("sync"); icons.json says which file that is.
//
// An SVG draws itself in currentColor, so the same file serves the dark and the light theme: the
// colour is decided here, from a theme token, when the icon is rendered. A name nothing defines
// comes back as an obviously wrong icon -- a magenta square, the same idea as a missing colour.
class Icons final : public QObject {
    Q_OBJECT
public:
    // Ordinary construction is allowed so tests can read a folder of their own. Application code
    // uses instance().
    using QObject::QObject;

    // The one registry the whole program draws from.
    static Icons &instance();

    // Reads resources/icons/icons.json. Returns false when it can't be read, which leaves whatever
    // was loaded before in place.
    bool load();

    // The icon for `name`, painted in `colorToken`'s colour. The default token is the ordinary text
    // colour, which is what a button or a tree row wants.
    QIcon icon(const QString &name,
               const QString &colorToken = QStringLiteral("color.text.primary")) const;

    // The same icon as a pixmap at one size, for a label that shows a picture rather than a button.
    QPixmap pixmap(const QString &name, int size,
                   const QString &colorToken = QStringLiteral("color.text.primary")) const;

    // An icon in a colour the caller already has, for a widget that paints itself from the palette
    // rather than from a token -- a selected tab drawing in the highlight's text colour, say.
    QPixmap pixmap(const QString &name, int size, const QColor &color) const;

    // Every logical name the registry knows, in the order icons.json lists them.
    QStringList names() const;

    // What an icon is for, as icons.json describes it. The gallery shows this.
    QString description(const QString &name) const;

    // Names that were asked for and the registry didn't have, in the order they were first missed.
    QStringList missingNames() const;
    void clearMissingNames();

    // Why the last load() failed, or empty when it worked.
    QString lastError() const { return m_lastError; }

    // Watches icons.json and the folder, and reloads when either changes. Debug builds turn this on
    // so a new SVG shows up without a restart.
    void setHotReload(bool enabled);
    bool hotReload() const { return m_watcher != nullptr; }

signals:
    // The registry was reloaded, or the theme changed underneath it: anything holding an icon should
    // ask again.
    void changed();

private:
    // Reads the registry on the first lookup when nothing has been loaded yet.
    void ensureLoaded() const;

    // The file contents for `name`, with currentColor already replaced by `color`, or empty when the
    // registry has no such name.
    QByteArray paintedSvg(const QString &name, const QColor &color) const;

    QJsonObject m_icons;
    QStringList m_order;
    QString m_file;
    QString m_folder;
    QString m_lastError;
    QFileSystemWatcher *m_watcher = nullptr;
    mutable bool m_triedDefaultLoad = false;
    mutable QStringList m_missing;
    mutable QHash<QString, QIcon> m_cache;
};

// Shorthand for Icons::instance().icon(...), which is how a widget asks for an icon.
QIcon themeIcon(const QString &name,
                const QString &colorToken = QStringLiteral("color.text.primary"));

/// The registry icon for a file's kind, from its name ("file-image" for a .psd, "file" when unknown).
QString fileKindIcon(const QString &path);

/// The colour token a file-kind icon is drawn in (pictures teal, 3D orange, sound purple, Unreal red,
/// and so on), from the icon's registry name; muted text for an icon that is not a kind.
QString kindColorToken(const QString &iconName);

/// The icon for an Unreal asset of kind `unrealKind` (core::unrealKindOf); empty kind gives "file".
QString unrealKindIcon(const QString &unrealKind);

// Shorthand for Icons::instance().pixmap(...).
QPixmap themeIconPixmap(const QString &name, int size,
                        const QString &colorToken = QStringLiteral("color.text.primary"));

} // namespace gitease::ui
