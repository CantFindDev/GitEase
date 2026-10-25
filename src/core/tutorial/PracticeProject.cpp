#include "core/tutorial/PracticeProject.h"

#include "core/i18n/Localization.h"
#include "core/resources/ResourcePaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace gitease::core {
namespace {

/// A person written as {"name": ..., "email": ...}.
PracticePerson personFrom(const QJsonObject &object)
{
    return {object.value(QStringLiteral("name")).toString(), object.value(QStringLiteral("email")).toString()};
}

/// A file's contents written as one string, as a list of lines (easier to read in the file), or as
/// {"file": "<name>"}, one of the generated files in resources/tutorial/files/ (tools/make-practice-files.py).
/// A file that can't be read gives nothing, which fromJson() refuses.
QByteArray contentFrom(const QJsonValue &value)
{
    if (value.isObject()) {
        QFile file(ResourcePaths::file(QStringLiteral("tutorial/files/") + value.toObject().value(QStringLiteral("file")).toString()));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    if (!value.isArray())
        return value.toString().toUtf8();
    QStringList lines;
    for (const QJsonValue &line : value.toArray())
        lines.append(line.toString());
    return (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
}

/// A change written as {"title", "path", "content"} or, adding a line, {"path", "add"}.
PracticeChange changeFrom(const QJsonObject &object)
{
    PracticeChange change;
    change.title = object.value(QStringLiteral("title")).toString();
    change.path = object.value(QStringLiteral("path")).toString();
    change.adds = object.contains(QStringLiteral("add"));
    change.content = contentFrom(object.value(change.adds ? QStringLiteral("add") : QStringLiteral("content")));
    if (change.adds && change.content.endsWith('\n'))
        change.content.chop(1);
    return change;
}

/// The folders setFolders() chose instead of the usual ones.
QString &folderOverride()
{
    static QString folder;
    return folder;
}

QString &onlineOverride()
{
    static QString online;
    return online;
}

} // namespace

std::optional<PracticeProject> PracticeProject::fromJson(const QByteArray &json)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    const QJsonObject root = document.object();
    PracticeProject project;
    const std::optional<QList<PracticeSnapshot>> history = historyFromJson(root.value(QStringLiteral("history")).toArray());
    if (!history)
        return std::nullopt;
    project.history = *history;
    project.teammate = personFrom(root.value(QStringLiteral("teammate")).toObject());
    project.teammateStory = changeFrom(root.value(QStringLiteral("teammateStory")).toObject());
    project.teammateTitle = changeFrom(root.value(QStringLiteral("teammateTitle")).toObject());
    const QJsonArray forMe = root.value(QStringLiteral("forMe")).toArray();
    for (const QJsonValue &value : forMe) {
        const PracticeChange change = changeFrom(value.toObject());
        if (!change.path.isEmpty())
            project.forMe.insert(change.path, change);
    }
    if (project.teammate.email.isEmpty() || project.teammateStory.path.isEmpty() || project.teammateTitle.path.isEmpty())
        return std::nullopt;
    return project;
}

std::optional<QList<PracticeSnapshot>> PracticeProject::historyFromJson(const QJsonArray &history)
{
    QList<PracticeSnapshot> snapshots;
    for (const QJsonValue &value : history) {
        const QJsonObject object = value.toObject();
        PracticeSnapshot snapshot;
        snapshot.author = personFrom(object.value(QStringLiteral("author")).toObject());
        snapshot.daysAgo = object.value(QStringLiteral("daysAgo")).toInt();
        snapshot.version = object.value(QStringLiteral("version")).toString(QStringLiteral("main"));
        snapshot.title = object.value(QStringLiteral("title")).toString();
        const QJsonObject files = object.value(QStringLiteral("files")).toObject();
        for (auto file = files.constBegin(); file != files.constEnd(); ++file) {
            const QByteArray content = contentFrom(file.value());
            if (content.isEmpty() && file.value().isObject())
                return std::nullopt; // a generated file that is missing
            snapshot.files.insert(file.key(), content);
        }
        if (snapshot.title.isEmpty() || snapshot.author.email.isEmpty() || snapshot.files.isEmpty())
            return std::nullopt;
        snapshots.append(snapshot);
    }
    if (snapshots.isEmpty() || snapshots.first().version != QLatin1String("main"))
        return std::nullopt;
    return snapshots;
}

std::optional<PracticeProject> PracticeProject::shipped(const QString &language)
{
    for (const QString &code : {language, QStringLiteral("en")}) {
        QFile file(ResourcePaths::file(QStringLiteral("tutorial/%1/practice.json").arg(code)));
        if (!code.isEmpty() && file.open(QIODevice::ReadOnly))
            return fromJson(file.readAll());
    }
    return std::nullopt;
}

void PracticeProject::setFolders(const QString &folder, const QString &online)
{
    folderOverride() = folder;
    onlineOverride() = online;
}

QString PracticeProject::defaultFolder()
{
    if (!folderOverride().isEmpty())
        return folderOverride();
    QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty())
        documents = QDir::homePath();
    return QDir(documents).filePath(L(QStringLiteral("tutorial.folderName")));
}

QString PracticeProject::onlineFolder()
{
    if (!onlineOverride().isEmpty())
        return onlineOverride();
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("practice-online.git"));
}

bool PracticeProject::isPractice(const QString &folder)
{
    return QFileInfo::exists(QDir(folder).filePath(QStringLiteral(".git/gitease/practice")));
}

bool PracticeProject::discard(const QString &folder)
{
    bool gone = true;
    if (isPractice(folder))
        gone = QDir(folder).removeRecursively();
    // The online copy carries its own mark (GitService::makePracticeProject); anything else there stays.
    const QString online = onlineFolder();
    if (QFileInfo::exists(QDir(online).filePath(QStringLiteral("gitease-practice"))))
        gone = QDir(online).removeRecursively() && gone;
    return gone;
}

QByteArray PracticeProject::withLineAdded(const QByteArray &content, const QByteArray &line)
{
    QByteArray added = content;
    if (!added.isEmpty() && !added.endsWith('\n'))
        added.append('\n');
    return added + line + '\n';
}

} // namespace gitease::core
