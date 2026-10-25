#include "core/lfs/IgnoreTemplates.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

namespace gitease::core::IgnoreTemplates {
namespace {

/// Clutter every operating system leaves in folders, added to every template.
QStringList systemClutter()
{
    return {QStringLiteral(".DS_Store"), QStringLiteral("Thumbs.db"), QStringLiteral("desktop.ini"), QStringLiteral("~$*")};
}

/// The per-computer file that remembers declined suggestions.
QString declinedPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("ignore-suggestions.json"));
}

/// Every non-comment line of `gitignore`, trimmed.
QSet<QString> presentLines(const QByteArray &gitignore)
{
    QSet<QString> present;
    for (const QByteArray &raw : gitignore.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (!line.isEmpty() && !line.startsWith(QLatin1Char('#')))
            present.insert(line);
    }
    return present;
}

} // namespace

const QList<IgnoreTemplate> &all()
{
    static const QList<IgnoreTemplate> templates = [] {
        const auto withClutter = [](QStringList lines) { return lines + systemClutter(); };
        return QList<IgnoreTemplate>{
            {QStringLiteral("unity"),
             withClutter({QStringLiteral("/[Ll]ibrary/"), QStringLiteral("/[Tt]emp/"), QStringLiteral("/[Oo]bj/"),
                          QStringLiteral("/[Bb]uild/"), QStringLiteral("/[Bb]uilds/"), QStringLiteral("/[Ll]ogs/"),
                          QStringLiteral("/[Uu]ser[Ss]ettings/"), QStringLiteral("/[Mm]emoryCaptures/"), QStringLiteral(".vs/"),
                          QStringLiteral("*.csproj"), QStringLiteral("*.sln"), QStringLiteral("*.user"), QStringLiteral("*.pidb"),
                          QStringLiteral("*.pdb"), QStringLiteral("*.mdb"), QStringLiteral("*.opendb"), QStringLiteral("*.VC.db")})},
            {QStringLiteral("unreal"),
             withClutter({QStringLiteral("/Binaries/"), QStringLiteral("/DerivedDataCache/"), QStringLiteral("/Intermediate/"),
                          QStringLiteral("/Saved/"), QStringLiteral(".vs/"), QStringLiteral("*.sln"), QStringLiteral("*.VC.db"),
                          QStringLiteral("*.opensdf"), QStringLiteral("*.sdf"), QStringLiteral("*.suo")})},
            {QStringLiteral("godot"),
             withClutter({QStringLiteral(".godot/"), QStringLiteral(".import/"), QStringLiteral("export_credentials.cfg"),
                          QStringLiteral("*.translation")})},
            // FMOD Studio's own per-computer folders beside a project's .fspro: its caches, the work it
            // keeps unsaved (and brings back when the project opens again) and each person's layout (docs/16).
            {QStringLiteral("fmod"),
             withClutter({QStringLiteral(".cache/"), QStringLiteral(".unsaved/"), QStringLiteral(".user/")})},
            {QStringLiteral("node"),
             withClutter({QStringLiteral("node_modules/"), QStringLiteral("dist/"), QStringLiteral(".npm/"),
                          QStringLiteral("npm-debug.log*")})},
            {QStringLiteral("python"),
             withClutter({QStringLiteral("__pycache__/"), QStringLiteral("*.py[cod]"), QStringLiteral(".venv/"),
                          QStringLiteral("venv/"), QStringLiteral(".pytest_cache/"), QStringLiteral("*.egg-info/")})},
        };
    }();
    return templates;
}

const IgnoreTemplate *find(const QString &id)
{
    for (const IgnoreTemplate &candidate : all()) {
        if (candidate.id == id)
            return &candidate;
    }
    return nullptr;
}

QStringList detect(const QStringList &folders, const QStringList &files)
{
    const auto hasFolder = [&folders](const char *name) {
        return folders.contains(QString::fromLatin1(name), Qt::CaseInsensitive);
    };
    const auto hasFile = [&files](const char *name) { return files.contains(QString::fromLatin1(name), Qt::CaseInsensitive); };
    const bool unreal = std::any_of(files.cbegin(), files.cend(), [](const QString &file) {
        return file.endsWith(QLatin1StringView(".uproject"), Qt::CaseInsensitive);
    });

    QStringList kinds;
    if (hasFolder("Assets") && hasFolder("ProjectSettings"))
        kinds.append(QStringLiteral("unity"));
    if (unreal)
        kinds.append(QStringLiteral("unreal"));
    if (hasFile("project.godot"))
        kinds.append(QStringLiteral("godot"));
    if (std::any_of(files.cbegin(), files.cend(),
                    [](const QString &file) { return file.endsWith(QLatin1StringView(".fspro"), Qt::CaseInsensitive); }))
        kinds.append(QStringLiteral("fmod"));
    if (hasFile("package.json"))
        kinds.append(QStringLiteral("node"));
    if (hasFile("pyproject.toml") || hasFile("requirements.txt") || hasFile("setup.py"))
        kinds.append(QStringLiteral("python"));
    return kinds;
}

QStringList missingLines(const IgnoreTemplate &ignoreTemplate, const QByteArray &gitignore)
{
    const QSet<QString> present = presentLines(gitignore);
    QStringList missing;
    for (const QString &line : ignoreTemplate.lines) {
        if (!present.contains(line))
            missing.append(line);
    }
    return missing;
}

QString suggestion(const QStringList &detected, const QByteArray &gitignore, const QStringList &declinedIds)
{
    for (const QString &id : detected) {
        const IgnoreTemplate *candidate = find(id);
        if (!candidate || declinedIds.contains(id))
            continue;
        const QStringList clutter = systemClutter();
        const QStringList missing = missingLines(*candidate, gitignore);
        const bool ownLineMissing = std::any_of(missing.cbegin(), missing.cend(),
                                                [&clutter](const QString &line) { return !clutter.contains(line); });
        if (ownLineMissing)
            return id;
    }
    return {};
}

QStringList declined(const QString &localFolder)
{
    if (localFolder.isEmpty())
        return {};
    QFile file(declinedPath(localFolder));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList ids;
    for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("declined")).toArray())
        ids.append(value.toString());
    return ids;
}

bool decline(const QString &localFolder, const QString &id)
{
    if (localFolder.isEmpty() || !QDir().mkpath(localFolder))
        return false;
    QStringList ids = declined(localFolder);
    if (!ids.contains(id))
        ids.append(id);
    QSaveFile file(declinedPath(localFolder));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("declined"), QJsonArray::fromStringList(ids)}}).toJson(QJsonDocument::Indented));
    return file.commit();
}

} // namespace gitease::core::IgnoreTemplates
