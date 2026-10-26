#include "core/local/ProjectConfig.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace gitease::core::ProjectConfig {

namespace {

/// The project's settings object, or an empty one when `json` is not one.
QJsonObject objectOf(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object();
}

/// `object` written back, with the schema version every config file carries.
QByteArray written(QJsonObject object)
{
    if (!object.contains(QStringLiteral("schemaVersion")))
        object.insert(QStringLiteral("schemaVersion"), 1);
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

/// `ours` and `theirs` put together against `base`, as merged() describes.
QJsonObject mergedObject(const QJsonObject &base, const QJsonObject &ours, const QJsonObject &theirs)
{
    QJsonObject result = ours;
    for (auto it = theirs.constBegin(); it != theirs.constEnd(); ++it) {
        const QJsonValue was = base.value(it.key());
        const QJsonValue mine = ours.value(it.key());
        if (it.value() == was || it.value() == mine)
            continue;
        if (mine == was)
            result.insert(it.key(), it.value());
        else if (mine.isObject() && it.value().isObject())
            result.insert(it.key(), mergedObject(was.toObject(), mine.toObject(), it.value().toObject()));
    }
    for (auto it = base.constBegin(); it != base.constEnd(); ++it) {
        if (!theirs.contains(it.key()) && ours.value(it.key()) == it.value())
            result.remove(it.key()); // they removed it, we left it alone
    }
    return result;
}

} // namespace

QByteArray merged(const QByteArray &base, const QByteArray &ours, const QByteArray &theirs)
{
    return written(mergedObject(objectOf(base), objectOf(ours), objectOf(theirs)));
}

std::optional<QList<SnapshotTag>> conventions(const QByteArray &json)
{
    const QJsonObject object = objectOf(json);
    if (object.contains(QStringLiteral("conventions"))) {
        QList<SnapshotTag> list;
        for (const QJsonValue &value : object.value(QStringLiteral("conventions")).toArray()) {
            const QJsonObject entry = value.toObject();
            SnapshotTag convention;
            convention.id = conventionWordFor(entry.value(QStringLiteral("word")).toString());
            const QString color = entry.value(QStringLiteral("color")).toString();
            if (convention.id.isEmpty())
                continue;
            if (const SnapshotTag *known = SnapshotTags::find(convention.id); known && !known->colorToken.isEmpty())
                convention.colorToken = known->colorToken;
            convention.color = SnapshotTags::isColor(color) ? color : QString();
            if (convention.color.isEmpty() && convention.colorToken.isEmpty())
                convention.color = QStringLiteral("grey");
            list.append(convention);
        }
        return list;
    }
    const QJsonArray legacy = object.value(QStringLiteral("tags")).toArray();
    if (legacy.isEmpty())
        return std::nullopt;
    QList<SnapshotTag> list = SnapshotTags::defaults();
    for (const QJsonValue &value : legacy) {
        const QJsonObject entry = value.toObject();
        const QString id = tagIdFor(entry.value(QStringLiteral("id")).toString());
        const QString color = entry.value(QStringLiteral("color")).toString();
        const bool taken = std::any_of(list.cbegin(), list.cend(), [&id](const SnapshotTag &known) { return known.id == id; });
        if (!id.isEmpty() && !taken)
            list.append({id, {}, {}, SnapshotTags::isColor(color) ? color : QStringLiteral("grey")});
    }
    return list;
}

QByteArray withConventions(const QByteArray &json, const QList<SnapshotTag> &conventions)
{
    QJsonObject object = objectOf(json);
    QJsonArray list;
    for (const SnapshotTag &convention : conventions)
        list.append(QJsonObject{{QStringLiteral("word"), convention.id}, {QStringLiteral("color"), convention.color}});
    object.insert(QStringLiteral("conventions"), list);
    object.remove(QStringLiteral("tags"));
    return written(object);
}

std::optional<QList<TagDefinition>> tags(const QByteArray &json)
{
    const QJsonObject object = objectOf(json);
    if (!object.contains(QStringLiteral("snapshotTags")))
        return std::nullopt;
    QList<TagDefinition> list;
    for (const QJsonValue &value : object.value(QStringLiteral("snapshotTags")).toArray()) {
        const QJsonObject entry = value.toObject();
        TagDefinition tag;
        tag.name = entry.value(QStringLiteral("name")).toString().trimmed();
        tag.id = tagIdFor(entry.value(QStringLiteral("id")).toString());
        if (tag.id.isEmpty())
            tag.id = tagIdFor(tag.name);
        tag.color = entry.value(QStringLiteral("color")).toString();
        if (!SnapshotTags::isColor(tag.color))
            tag.color = QStringLiteral("grey");
        if (!tag.id.isEmpty() && !tag.name.isEmpty())
            list.append(tag);
    }
    return list;
}

QByteArray withTags(const QByteArray &json, const QList<TagDefinition> &tags)
{
    QJsonObject object = objectOf(json);
    QJsonArray list;
    for (const TagDefinition &tag : tags)
        list.append(QJsonObject{{QStringLiteral("id"), tag.id}, {QStringLiteral("name"), tag.name}, {QStringLiteral("color"), tag.color}});
    object.insert(QStringLiteral("snapshotTags"), list);
    return written(object);
}

QHash<QString, int> versionColors(const QByteArray &json)
{
    QHash<QString, int> colors;
    const QJsonObject chosen = objectOf(json).value(QStringLiteral("versionColors")).toObject();
    for (auto it = chosen.constBegin(); it != chosen.constEnd(); ++it) {
        if (it.value().isDouble() && it.value().toInt() >= 0)
            colors.insert(it.key(), it.value().toInt());
    }
    return colors;
}

QByteArray withVersionColor(const QByteArray &json, const QString &name, int index)
{
    QJsonObject object = objectOf(json);
    QJsonObject chosen = object.value(QStringLiteral("versionColors")).toObject();
    if (index < 0)
        chosen.remove(name);
    else
        chosen.insert(name, index);
    if (chosen.isEmpty())
        object.remove(QStringLiteral("versionColors"));
    else
        object.insert(QStringLiteral("versionColors"), chosen);
    return written(object);
}

std::optional<QString> mainFile(const QByteArray &json)
{
    const QJsonValue value = objectOf(json).value(QStringLiteral("mainFile"));
    if (!value.isString())
        return std::nullopt;
    return value.toString();
}

QByteArray withMainFile(const QByteArray &json, const std::optional<QString> &path)
{
    QJsonObject object = objectOf(json);
    if (path)
        object.insert(QStringLiteral("mainFile"), *path);
    else
        object.remove(QStringLiteral("mainFile"));
    return written(object);
}

namespace {

/// The non-empty strings in `value`, trimmed, when it is an array.
QStringList stringsOf(const QJsonValue &value)
{
    QStringList strings;
    for (const QJsonValue &item : value.toArray()) {
        const QString text = item.toString().trimmed();
        if (!text.isEmpty() && !strings.contains(text))
            strings.append(text);
    }
    return strings;
}

} // namespace

AutoReserve autoReserve(const QByteArray &json)
{
    const QJsonObject object = objectOf(json).value(QStringLiteral("autoReserve")).toObject();
    AutoReserve settings;
    settings.enabled = object.value(QStringLiteral("enabled")).toBool(true);
    settings.textKinds = object.value(QStringLiteral("textKinds")).toBool(false);
    settings.offVersions = stringsOf(object.value(QStringLiteral("offVersions")));
    settings.skippedFolders = stringsOf(object.value(QStringLiteral("skippedFolders")));
    return settings;
}

QByteArray withAutoReserve(const QByteArray &json, const AutoReserve &settings)
{
    QJsonObject object = objectOf(json);
    QJsonObject chosen;
    chosen.insert(QStringLiteral("enabled"), settings.enabled);
    chosen.insert(QStringLiteral("textKinds"), settings.textKinds);
    chosen.insert(QStringLiteral("offVersions"), QJsonArray::fromStringList(settings.offVersions));
    chosen.insert(QStringLiteral("skippedFolders"), QJsonArray::fromStringList(settings.skippedFolders));
    object.insert(QStringLiteral("autoReserve"), chosen);
    return written(object);
}

OtherVersions otherVersions(const QByteArray &json)
{
    const QJsonObject object = objectOf(json).value(QStringLiteral("otherVersions")).toObject();
    OtherVersions settings;
    settings.enabled = object.value(QStringLiteral("enabled")).toBool(true);
    settings.days = std::clamp(object.value(QStringLiteral("days")).toInt(settings.days), 1, kOtherVersionsMaxDays);
    settings.skippedVersions = stringsOf(object.value(QStringLiteral("skippedVersions")));
    return settings;
}

QByteArray withOtherVersions(const QByteArray &json, const OtherVersions &settings)
{
    QJsonObject object = objectOf(json);
    QJsonObject chosen;
    chosen.insert(QStringLiteral("enabled"), settings.enabled);
    chosen.insert(QStringLiteral("days"), std::clamp(settings.days, 1, kOtherVersionsMaxDays));
    chosen.insert(QStringLiteral("skippedVersions"), QJsonArray::fromStringList(settings.skippedVersions));
    object.insert(QStringLiteral("otherVersions"), chosen);
    return written(object);
}

ProjectLook look(const QByteArray &json)
{
    const QJsonObject project = objectOf(json).value(QStringLiteral("project")).toObject();
    ProjectLook chosen;
    chosen.name = project.value(QStringLiteral("name")).toString().trimmed();
    chosen.icon = project.value(QStringLiteral("icon")).toString().trimmed();
    chosen.colorIndex = project.value(QStringLiteral("color")).isDouble() ? project.value(QStringLiteral("color")).toInt() : -1;
    return chosen;
}

QByteArray withLook(const QByteArray &json, const ProjectLook &look)
{
    QJsonObject object = objectOf(json);
    QJsonObject project;
    if (!look.name.trimmed().isEmpty())
        project.insert(QStringLiteral("name"), look.name.trimmed());
    if (!look.icon.trimmed().isEmpty())
        project.insert(QStringLiteral("icon"), look.icon.trimmed());
    if (look.colorIndex >= 0)
        project.insert(QStringLiteral("color"), look.colorIndex);
    if (project.isEmpty())
        object.remove(QStringLiteral("project"));
    else
        object.insert(QStringLiteral("project"), project);
    return written(object);
}

ProjectLook shownLook(const ProjectLook &chosen, const QString &folderName, int colorCount)
{
    ProjectLook shown = chosen;
    if (shown.name.isEmpty())
        shown.name = folderName;
    if (colorCount > 0 && (shown.colorIndex < 0 || shown.colorIndex >= colorCount)) {
        uint hash = 0;
        for (const QChar c : shown.name.toLower())
            hash = hash * 31 + c.unicode();
        shown.colorIndex = int(hash % uint(colorCount));
    }
    return shown;
}

QString initialsOf(const QString &name)
{
    QStringList words;
    QString current;
    for (const QChar c : name) {
        if (c.isLetterOrNumber()) {
            current += c;
        } else if (!current.isEmpty()) {
            words.append(current);
            current.clear();
        }
    }
    if (!current.isEmpty())
        words.append(current);
    if (words.isEmpty())
        return QStringLiteral("?");
    if (words.size() == 1)
        return words.first().left(2).toUpper();
    return (words.at(0).left(1) + words.at(1).left(1)).toUpper();
}

QString tagIdFor(const QString &name)
{
    QString id;
    bool dash = false;
    QString plain = name.trimmed().toLower();
    plain.replace(QChar(0x0131), QLatin1Char('i'));
    for (const QChar c : plain.normalized(QString::NormalizationForm_KD)) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        if ((c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('0') && c <= QLatin1Char('9'))) {
            if (dash && !id.isEmpty())
                id += QLatin1Char('-');
            id += c;
            dash = false;
        } else {
            dash = true;
        }
    }
    return id;
}

QString conventionWordFor(const QString &name)
{
    QString word;
    bool dash = false;
    QString plain = name.trimmed();
    plain.replace(QChar(0x0131), QLatin1Char('i'));
    for (const QChar c : plain.normalized(QString::NormalizationForm_KD)) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        const bool letter = (c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'));
        if (letter || (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || c == QLatin1Char('_')) {
            if (dash && !word.isEmpty())
                word += QLatin1Char('-');
            word += c;
            dash = false;
        } else {
            dash = true;
        }
    }
    return word;
}

} // namespace gitease::core::ProjectConfig
