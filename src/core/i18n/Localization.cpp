#include "core/i18n/Localization.h"

#include "core/resources/ResourcePaths.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>

namespace gitease::core {
namespace {

// The file name for a language and wording set: "tr.git.json", or "en.json" for the plain set.
QString fileNameFor(const QString &language, bool gitWording)
{
    return gitWording ? QStringLiteral("i18n/%1.git.json").arg(language)
                      : QStringLiteral("i18n/%1.json").arg(language);
}

// Replaces every {name} in `text` with the matching parameter. Placeholders with no parameter are
// left as they are, so a mistyped name shows up instead of turning into a blank.
QString fillPlaceholders(QString text, const QVariantMap &parameters)
{
    for (auto it = parameters.cbegin(); it != parameters.cend(); ++it)
        text.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value().toString());
    return text;
}

} // namespace

Localization &Localization::instance()
{
    static Localization shared;
    return shared;
}

QList<Localization::Language> Localization::availableLanguages()
{
    // "tr.json" or "pt-BR.json"; not "_keys.json" or the "en.git.json" overlays.
    static const QRegularExpression plain(QStringLiteral("^([A-Za-z]{2,3}(?:-[A-Za-z0-9]+)*)\\.json$"));
    QList<Language> languages;
    const QDir folder(ResourcePaths::file(QStringLiteral("i18n")));
    for (const QString &fileName : folder.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        const QRegularExpressionMatch match = plain.match(fileName);
        if (!match.hasMatch())
            continue;
        Language one{match.captured(1), match.captured(1)};
        QFile file(folder.filePath(fileName));
        if (file.open(QIODevice::ReadOnly)) {
            const QString name = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("_language")).toString();
            if (!name.isEmpty())
                one.name = name;
        }
        languages.append(one);
    }
    std::sort(languages.begin(), languages.end(), [](const Language &a, const Language &b) {
        if ((a.code == QLatin1StringView("en")) != (b.code == QLatin1StringView("en")))
            return a.code == QLatin1StringView("en");
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return languages;
}

bool Localization::load(const QString &language, bool gitWording)
{
    m_layers.clear();
    m_files.clear();
    m_triedDefaultLoad = true;
    clearMissingKeys();

    const QString requested = language.isEmpty() ? QStringLiteral("en") : language;
    // Highest priority first: the wording overlay, then the language, then English underneath both.
    if (gitWording)
        addLayer(fileNameFor(requested, true));
    const bool hasLanguage = addLayer(fileNameFor(requested, false));
    if (gitWording && requested != QStringLiteral("en"))
        addLayer(fileNameFor(QStringLiteral("en"), true));
    const bool hasEnglish = requested == QStringLiteral("en") ? hasLanguage
                                                              : addLayer(fileNameFor(QStringLiteral("en"), false));

    m_language = hasLanguage ? requested : QStringLiteral("en");
    m_gitWording = gitWording;

    if (m_watcher) {
        // Point the watcher at whatever set of files we just ended up with.
        const QStringList watched = m_watcher->files();
        if (!watched.isEmpty())
            m_watcher->removePaths(watched);
        if (!m_files.isEmpty())
            m_watcher->addPaths(m_files);
    }
    return hasEnglish || hasLanguage;
}

bool Localization::addLayer(const QString &relativePath)
{
    const QString path = ResourcePaths::file(relativePath);
    if (path.isEmpty())
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return false; // a broken file contributes nothing rather than taking the program down

    m_layers.append(document.object());
    m_files.append(path);
    return true;
}

void Localization::ensureLoaded() const
{
    if (!m_layers.isEmpty() || m_triedDefaultLoad)
        return;
    m_triedDefaultLoad = true;
    const_cast<Localization *>(this)->load(QStringLiteral("en"));
}

QJsonValue Localization::lookup(const QString &key) const
{
    ensureLoaded();
    const QStringList parts = key.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return {};

    for (const QJsonObject &layer : m_layers) {
        QJsonValue value = layer;
        bool found = true;
        for (const QString &part : parts) {
            if (!value.isObject()) {
                found = false;
                break;
            }
            const QJsonObject object = value.toObject();
            const auto it = object.constFind(part);
            if (it == object.constEnd()) {
                found = false;
                break;
            }
            value = *it;
        }
        if (found && !value.isUndefined())
            return value;
    }
    return {};
}

QString Localization::text(const QString &key, const QVariantMap &parameters) const
{
    const QJsonValue value = lookup(key);
    if (!value.isString()) {
        if (!m_missingSeen.contains(key)) {
            m_missingSeen.insert(key);
            m_missing.append(key);
        }
        return m_showMissingKeys ? key : QString();
    }
    return fillPlaceholders(value.toString(), parameters);
}

QString Localization::plural(const QString &key, int count, const QVariantMap &parameters) const
{
    QVariantMap withCount = parameters;
    withCount.insert(QStringLiteral("count"), count);
    const QString form = count == 1 ? QStringLiteral("one") : QStringLiteral("other");
    const QString exact = key + QLatin1Char('.') + form;
    // Fall back to "other" when a file only wrote one form, rather than reporting the key missing.
    if (lookup(exact).isString())
        return text(exact, withCount);
    return text(key + QStringLiteral(".other"), withCount);
}

bool Localization::has(const QString &key) const
{
    return lookup(key).isString() || lookup(key).isObject();
}

QStringList Localization::missingKeys() const
{
    return m_missing;
}

void Localization::clearMissingKeys()
{
    m_missing.clear();
    m_missingSeen.clear();
}

void Localization::setHotReload(bool enabled)
{
    if (enabled == (m_watcher != nullptr))
        return;
    if (!enabled) {
        delete m_watcher;
        m_watcher = nullptr;
        return;
    }
    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        // Editors often replace a file instead of writing into it, which drops the watch.
        reload();
        if (m_watcher && !m_watcher->files().contains(path) && QFile::exists(path))
            m_watcher->addPath(path);
    });
    if (!m_files.isEmpty())
        m_watcher->addPaths(m_files);
}

void Localization::reload()
{
    const QString language = m_language;
    const bool gitWording = m_gitWording;
    load(language, gitWording);
    emit changed();
}

QString L(const QString &key, const QVariantMap &parameters)
{
    return Localization::instance().text(key, parameters);
}

QString Ln(const QString &key, int count, const QVariantMap &parameters)
{
    return Localization::instance().plural(key, count, parameters);
}

} // namespace gitease::core
