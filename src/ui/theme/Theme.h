#pragma once

#include <QColor>
#include <QFont>
#include <QJsonObject>
#include <QObject>
#include <QStringList>

class QFileSystemWatcher;

namespace gitease::ui {

// Every colour and size GitEase draws with, read from resources/themes/*.json so they can be
// changed by hand without recompiling (docs/09).
//
// A token is a dotted path into the file ("color.state.modified"). A token nothing defines comes
// back as an obviously wrong colour (magenta) rather than silently as black, so a typo is visible
// on screen instead of looking like a deliberate choice.
class Theme final : public QObject {
    Q_OBJECT
public:
    // Ordinary construction is allowed so tests can load a file of their own without disturbing
    // the shared one. Application code uses instance().
    using QObject::QObject;

    // The one theme the whole program draws from.
    static Theme &instance();

    // Reads resources/themes/<name>.json ("dark" or "light"). Returns false when it can't be read,
    // which leaves whatever was loaded before in place.
    bool load(const QString &name);
    QString name() const { return m_name; }

    QColor color(const QString &token) const;
    // A colour with the alpha from `alphaToken` applied, for the translucent fills that read well
    // on both a light and a dark background.
    QColor colorWithAlpha(const QString &token, const QString &alphaToken) const;

    int space(const QString &token) const;
    int radius(const QString &token) const;

    // A component size from the theme's `size` group ("row.file", "pane.railDefault"), or
    // `fallback` when the theme has none, so a missing size never collapses a widget to nothing.
    int size(const QString &token, int fallback = 0) const;

    // The height of a row whose minimum is `sizeToken`: never less than the token, and never less
    // than the font's own line height plus `verticalPadding` above and below, so rows grow with a
    // bigger system font instead of clipping their text.
    int rowHeight(const QString &sizeToken, const QFont &font, int verticalPadding) const;

    // The font for a size token ("sm", "md", "lg", "title", "hero", "display"), in the theme's own
    // family. monoFont is the same scale in the fixed-width family, for anything that has to line
    // up in columns: git output, diffs, a device code.
    QFont font(const QString &sizeToken) const;
    QFont monoFont(const QString &sizeToken) const;

    // How much bigger the operating system's UI font is than the size the type scale was drawn
    // against, so "make text bigger" still enlarges everything. Application measures it before the
    // bundled font is put in place; 1.0 until then.
    void setSystemFontScale(double scale);
    double systemFontScale() const { return m_systemFontScale; }

    int number(const QString &token, int fallback = 0) const;
    double alpha(const QString &token, double fallback = 1.0) const;

    // The CSS for a translucent box in `colorToken`'s colour, which is how every notice bar and
    // raised panel is drawn: translucent so the same rule reads on a light and a dark background.
    QString tintedBoxCss(const QString &colorToken, const QString &fillAlphaToken,
                         const QString &borderAlphaToken,
                         const QString &radiusToken = QStringLiteral("md")) const;

    // The colour for version lane `index`, wrapping round if a project somehow has more versions
    // than the theme has colours.
    QColor versionColor(int index) const;
    int versionColorCount() const;

    // The fill for an initials avatar, picked from the theme's avatar list by `index`, wrapping round.
    QColor avatarColor(int index) const;
    int avatarColorCount() const;

    // Tokens that were asked for and the file didn't have, in the order they were first missed.
    QStringList missingTokens() const;
    void clearMissingTokens();

    // Why the last load() refused a file, naming the offending token, or empty when it was fine.
    QString lastError() const { return m_lastError; }

    // Watches the file and reloads it when it changes, emitting changed(). Debug builds turn this
    // on so editing a colour shows up without a restart.
    void setHotReload(bool enabled);
    bool hotReload() const { return m_watcher != nullptr; }

signals:
    // The file was reloaded: anything that cached a colour should ask again and repaint.
    void changed();

private:
    // Reads the file on the first lookup when nothing has been loaded yet.
    void ensureLoaded() const;

    // The raw value at a dotted token path, or an undefined value.
    QJsonValue lookup(const QString &token) const;

    // Entry `index` of a colour list token, wrapping round, or magenta when the list is missing.
    QColor listColor(const QString &token, int index) const;

    // The families for "type.family" or "type.mono", longest-standing first.
    QStringList families(const QString &token) const;

    QJsonObject m_tokens;
    QString m_name;
    QString m_file;
    QString m_lastError;
    double m_systemFontScale = 1.0;
    QFileSystemWatcher *m_watcher = nullptr;
    mutable bool m_triedDefaultLoad = false;
    mutable QStringList m_missing;
};

// Shorthand for Theme::instance().color(...), which is how widgets ask for a colour.
QColor themeColor(const QString &token);

// Shorthand for Theme::instance().space(...).
int themeSpace(const QString &token);

// Shorthand for Theme::instance().radius(...).
int themeRadius(const QString &token);

// Shorthand for Theme::instance().size(...).
int themeSize(const QString &token, int fallback = 0);

// Shorthand for Theme::instance().font(...) and ::monoFont(...), which is how widgets ask for a
// size instead of multiplying the application font by a number of their own.
QFont themeFont(const QString &sizeToken);
QFont themeMonoFont(const QString &sizeToken);

} // namespace gitease::ui
