#include "core/model/LineUp.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace gitease::core {

QString LineUpPlan::toText() const
{
    const QJsonObject object{{QStringLiteral("versions"), QJsonArray::fromStringList(versions)},
                             {QStringLiteral("refs"), QJsonArray::fromStringList(refs)},
                             {QStringLiteral("names"), QJsonArray::fromStringList(names)},
                             {QStringLiteral("upload"), upload}};
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

LineUpPlan LineUpPlan::fromText(const QString &text)
{
    const QJsonObject object = QJsonDocument::fromJson(text.toUtf8()).object();
    const auto list = [&object](const char *key) {
        QStringList values;
        for (const QJsonValue &value : object.value(QLatin1StringView(key)).toArray())
            values.append(value.toString());
        return values;
    };
    LineUpPlan plan;
    plan.versions = list("versions");
    plan.refs = list("refs");
    plan.names = list("names");
    plan.upload = object.value(QLatin1StringView("upload")).toBool();
    if (plan.names.size() != plan.refs.size())
        return {};
    return plan;
}

LineUpPlan planLineUp(const QStringList &versions, const QString &current, const QSet<QString> &refs,
                      const std::function<QString(const QString &)> &localBranch, const QString &remote, bool upload)
{
    LineUpPlan plan;
    plan.upload = upload;
    plan.versions.append(current);
    for (const QString &version : versions) {
        if (!version.isEmpty() && !plan.versions.contains(version))
            plan.versions.append(version);
    }
    const auto add = [&plan, &refs](const QString &ref, const QString &name) {
        if (refs.contains(ref) && !plan.refs.contains(ref)) {
            plan.refs.append(ref);
            plan.names.append(name);
        }
    };
    const QString online = QStringLiteral("refs/remotes/%1/").arg(remote);
    if (!remote.isEmpty())
        add(online + current, current);
    for (const QString &version : std::as_const(plan.versions)) {
        if (version == current)
            continue;
        add(QStringLiteral("refs/heads/") + localBranch(version), version);
        if (!remote.isEmpty())
            add(online + version, version);
    }
    return plan;
}

} // namespace gitease::core
