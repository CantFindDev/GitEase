#include "core/local/Drafts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace gitease::core::Drafts {

namespace {

constexpr int kSchemaVersion = 1;

/// The draft file inside `localFolder`.
QString draftPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("draft.json"));
}

/// The JSON object stored in `path`, or an empty one when it is missing or not an object.
QJsonObject readObject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

} // namespace

Draft read(const QString &localFolder)
{
    if (localFolder.isEmpty())
        return {};
    const QJsonObject object = readObject(draftPath(localFolder));
    Draft draft;
    draft.title = object.value(QLatin1StringView("title")).toString();
    draft.description = object.value(QLatin1StringView("description")).toString();
    draft.tag = object.value(QLatin1StringView("tag")).toString();
    draft.scope = object.value(QLatin1StringView("scope")).toString();
    draft.breaking = object.value(QLatin1StringView("breaking")).toBool();
    return draft;
}

bool write(const QString &localFolder, const Draft &draft)
{
    if (localFolder.isEmpty())
        return false;
    const QString path = draftPath(localFolder);
    if (draft.isEmpty())
        return !QFileInfo::exists(path) || QFile::remove(path);

    if (!QDir().mkpath(localFolder))
        return false;
    QJsonObject object = readObject(path);
    object.insert(QStringLiteral("schemaVersion"), kSchemaVersion);
    object.insert(QStringLiteral("title"), draft.title);
    object.insert(QStringLiteral("description"), draft.description);
    object.insert(QStringLiteral("tag"), draft.tag);
    object.insert(QStringLiteral("scope"), draft.scope);
    object.insert(QStringLiteral("breaking"), draft.breaking);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    return file.commit();
}

} // namespace gitease::core::Drafts
