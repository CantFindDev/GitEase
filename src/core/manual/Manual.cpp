#include "core/manual/Manual.h"

#include "core/resources/ResourcePaths.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace gitease::core::Manual {
namespace {

QByteArray readFile(const QString &relative)
{
    const QString path = ResourcePaths::file(relative);
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

QString folderOf(const QString &language)
{
    return QStringLiteral("manual/") + (language.isEmpty() ? QStringLiteral("en") : language) + QLatin1Char('/');
}

} // namespace

QList<ManualCategory> load(const QString &language)
{
    QByteArray json = readFile(folderOf(language) + QStringLiteral("index.json"));
    if (json.isEmpty())
        json = readFile(folderOf(QStringLiteral("en")) + QStringLiteral("index.json"));
    QList<ManualCategory> categories;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).object().value(QStringLiteral("categories")).toArray()) {
        const QJsonObject object = value.toObject();
        ManualCategory category;
        category.id = object.value(QStringLiteral("id")).toString();
        category.title = object.value(QStringLiteral("title")).toString();
        category.icon = object.value(QStringLiteral("icon")).toString();
        for (const QJsonValue &item : object.value(QStringLiteral("topics")).toArray()) {
            const QJsonObject topicObject = item.toObject();
            ManualTopic topic;
            const QString name = topicObject.value(QStringLiteral("id")).toString();
            topic.id = category.id + QLatin1Char('/') + name;
            topic.title = topicObject.value(QStringLiteral("title")).toString();
            topic.category = category.id;
            topic.file = category.id + QLatin1Char('/') + name + QStringLiteral(".md");
            if (!name.isEmpty())
                category.topics.append(topic);
        }
        if (!category.id.isEmpty() && !category.topics.isEmpty())
            categories.append(category);
    }
    return categories;
}

QString text(const QString &language, const ManualTopic &topic)
{
    QByteArray markdown = readFile(folderOf(language) + topic.file);
    if (markdown.isEmpty())
        markdown = readFile(folderOf(QStringLiteral("en")) + topic.file);
    return QString::fromUtf8(markdown);
}

const ManualTopic *find(const QList<ManualCategory> &categories, const QString &id)
{
    for (const ManualCategory &category : categories) {
        for (const ManualTopic &topic : category.topics) {
            if (topic.id == id)
                return &topic;
        }
    }
    return nullptr;
}

QList<ManualTopic> allTopics(const QList<ManualCategory> &categories)
{
    QList<ManualTopic> topics;
    for (const ManualCategory &category : categories)
        topics += category.topics;
    return topics;
}

QList<ManualTopic> search(const QList<ManualCategory> &categories, const QHash<QString, QString> &texts, const QString &query)
{
    const QStringList words = query.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return allTopics(categories);
    const auto matchesAll = [&words](const QString &haystack) {
        return std::all_of(words.cbegin(), words.cend(), [&haystack](const QString &word) {
            return haystack.contains(word, Qt::CaseInsensitive);
        });
    };
    QList<ManualTopic> inTitle;
    QList<ManualTopic> inText;
    for (const ManualTopic &topic : allTopics(categories)) {
        if (matchesAll(topic.title))
            inTitle.append(topic);
        else if (matchesAll(topic.title + QLatin1Char('\n') + texts.value(topic.id)))
            inText.append(topic);
    }
    return inTitle + inText;
}

} // namespace gitease::core::Manual
