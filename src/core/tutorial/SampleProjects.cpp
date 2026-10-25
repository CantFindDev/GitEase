#include "core/tutorial/SampleProjects.h"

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

QList<SampleProject> SampleProject::fromJson(const QByteArray &json, const std::optional<PracticeProject> &practice)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return {};
    QList<SampleProject> samples;
    for (const QJsonValue &value : document.object().value(QStringLiteral("samples")).toArray()) {
        const QJsonObject object = value.toObject();
        SampleProject sample;
        sample.id = object.value(QStringLiteral("id")).toString();
        sample.title = object.value(QStringLiteral("title")).toString();
        sample.description = object.value(QStringLiteral("description")).toString();
        sample.icon = object.value(QStringLiteral("icon")).toString(QStringLiteral("folder"));
        if (object.value(QStringLiteral("fromPractice")).toBool()) {
            if (!practice)
                return {};
            sample.project.history = practice->history;
        } else {
            const std::optional<QList<PracticeSnapshot>> history = PracticeProject::historyFromJson(object.value(QStringLiteral("history")).toArray());
            if (!history)
                return {};
            sample.project.history = *history;
        }
        if (sample.id.isEmpty() || sample.title.isEmpty())
            return {};
        samples.append(sample);
    }
    return samples;
}

QList<SampleProject> SampleProject::shipped(const QString &language)
{
    for (const QString &code : {language, QStringLiteral("en")}) {
        QFile file(ResourcePaths::file(QStringLiteral("samples/%1/samples.json").arg(code)));
        if (!code.isEmpty() && file.open(QIODevice::ReadOnly))
            return fromJson(file.readAll(), PracticeProject::shipped(language));
    }
    return {};
}

QString SampleProject::freeFolderFor(const SampleProject &sample)
{
    QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty())
        documents = QDir::homePath();
    const QString first = QDir(QDir(documents).filePath(L(QStringLiteral("samples.folderName")))).filePath(sample.title);
    QString folder = first;
    for (int number = 2; QFileInfo::exists(folder); ++number)
        folder = first + QLatin1Char(' ') + QString::number(number);
    return folder;
}

QString SampleProject::onlineFolderFor(const SampleProject &sample)
{
    const QString base = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("samples-online"));
    // One online copy per copy made: a second copy of the same sample gets its own.
    const QString first = QDir(base).filePath(sample.id + QStringLiteral(".git"));
    QString folder = first;
    for (int number = 2; QFileInfo::exists(folder); ++number)
        folder = QDir(base).filePath(sample.id + QLatin1Char('-') + QString::number(number) + QStringLiteral(".git"));
    return folder;
}

} // namespace gitease::core
