#pragma once

#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

class QFileSystemWatcher;

namespace gitease::core {

// Every user-visible sentence, read from resources/i18n/*.json so wording can be changed by hand
// without recompiling (docs/09).
//
// A key is a dotted path into the file ("changes.discard.title"). Lookup falls back layer by layer
// -- the Git-wording overlay, then the chosen language, then English -- so a half-finished
// translation still reads as English instead of showing a raw key.
class Localization final : public QObject {
    Q_OBJECT
public:
    // Ordinary construction is allowed so tests can load a file set of their own without
    // disturbing the shared instance. Application code uses instance().
    using QObject::QObject;

    // The one instance the whole program shares. Usable before load(), where it returns key paths.
    static Localization &instance();

    // A language GitEase has wording for: its code ("tr") and its name in itself ("Türkçe").
    struct Language {
        QString code;
        QString name;
    };
    // Every language with a file in resources/i18n/, English first, then by name. The name is the
    // file's "_language" (the code when it has none), so adding a language adds a file and no code.
    static QList<Language> availableLanguages();

    // Loads `language` (e.g. "tr") with English underneath it, from the resource folder.
    // `gitWording` lays the "original Git words" set on top (docs/01). Returns false only when even
    // English couldn't be read, which means the resource folder is missing or broken.
    bool load(const QString &language, bool gitWording = false);

    // The language actually loaded, which is "en" when the requested one had no file.
    QString language() const { return m_language; }
    bool gitWording() const { return m_gitWording; }

    // The sentence at `key`, with every {name} replaced by `parameters`. A placeholder with no
    // matching parameter is left alone, so a wrong name is visible rather than silently blank.
    QString text(const QString &key, const QVariantMap &parameters = {}) const;

    // The "one" or "other" form under `key`, chosen by `count`. {count} is always available to the
    // sentence, so a file needs no extra parameter for the number itself.
    QString plural(const QString &key, int count, const QVariantMap &parameters = {}) const;

    // Whether any loaded layer has `key`. Used by the tooling that reports missing keys.
    bool has(const QString &key) const;

    // Every key that was asked for and no layer had, in the order they were first missed.
    QStringList missingKeys() const;
    void clearMissingKeys();

    // What a missing key produces: the key path itself (the debug default, so a gap is obvious on
    // screen) or an empty string. English is always tried first either way.
    void setShowsMissingKeys(bool shows) { m_showMissingKeys = shows; }

    // Watches the loaded files and reloads them when they change, emitting changed(). Debug builds
    // turn this on so editing a sentence shows up without a restart.
    void setHotReload(bool enabled);
    bool hotReload() const { return m_watcher != nullptr; }

signals:
    // The files were reloaded: anything showing text should ask for it again.
    void changed();

private:
    // Reads English on the first lookup when nothing has been loaded yet, so a caller that forgot
    // to call load() still gets sentences instead of key paths.
    void ensureLoaded() const;

    // Reads one file into a layer. A missing or malformed file simply contributes nothing.
    bool addLayer(const QString &relativePath);

    // The raw value at a dotted key path, searching the layers in priority order.
    QJsonValue lookup(const QString &key) const;

    // Re-reads every file that is currently loaded, keeping the same language and wording set.
    void reload();

    QList<QJsonObject> m_layers;   // highest priority first
    QStringList m_files;           // absolute paths, for the watcher
    QString m_language = QStringLiteral("en");
    bool m_gitWording = false;
    bool m_showMissingKeys = true;
    QFileSystemWatcher *m_watcher = nullptr;
    mutable bool m_triedDefaultLoad = false;
    mutable QStringList m_missing;
    mutable QSet<QString> m_missingSeen;
};

// Shorthand for Localization::instance().text(...), which is how nearly all UI code reads a string.
QString L(const QString &key, const QVariantMap &parameters = {});

// Shorthand for Localization::instance().plural(...).
QString Ln(const QString &key, int count, const QVariantMap &parameters = {});

} // namespace gitease::core
