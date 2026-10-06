#include "core/errors/ErrorCatalog.h"

#include "core/i18n/Localization.h"
#include "core/resources/ResourcePaths.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <optional>

namespace gitease::core {
namespace {

using Kind = UserFacingError::Kind;
using Severity = UserFacingError::Severity;

// One thing to try while working out what an error is: some phrases, and the error they mean.
// Kept apart from the entries because a service's rules are tried at their own point in the order.
struct MatchRule {
    QString id;
    int order = 0;
    QStringList phrases;
    QString hostName; ///< the service whose own words these are ("GitLab"); empty for git's
};

// Everything loaded from the data files. Kept in one place so a reload swaps it all at once.
struct Catalog {
    QList<ErrorEntry> entries;
    QHash<QString, int> byId;     // id -> index into entries
    QList<MatchRule> rules;       // sorted by order
    QHash<QString, QHash<QString, QVariantMap>> hostWording; // host name -> id -> field -> sentence
    QString host;        // the first host's id, used for file names, e.g. "github"
    QString hostName;    // what the person is shown when no host's own words matched, e.g. "GitHub"
    bool loaded = false;
};

Catalog &catalog()
{
    static Catalog shared;
    return shared;
}

// The Kind names as they are written in rules.json. An unknown name falls back to Unknown rather
// than failing the load, so a newer data file can name a kind this build has never heard of.
Kind kindFromName(const QString &name)
{
    static const QHash<QString, Kind> kinds{
        {QStringLiteral("GitNotRunnable"), Kind::GitNotRunnable},
        {QStringLiteral("NotARepository"), Kind::NotARepository},
        {QStringLiteral("UntrustedFolder"), Kind::UntrustedFolder},
        {QStringLiteral("FileInUse"), Kind::FileInUse},
        {QStringLiteral("PathTooLong"), Kind::PathTooLong},
        {QStringLiteral("RepositoryBusy"), Kind::RepositoryBusy},
        {QStringLiteral("NetworkUnavailable"), Kind::NetworkUnavailable},
        {QStringLiteral("SignInFailed"), Kind::SignInFailed},
        {QStringLiteral("IdentityMissing"), Kind::IdentityMissing},
        {QStringLiteral("NotAllowed"), Kind::NotAllowed},
        {QStringLiteral("NeedsNewVersion"), Kind::NeedsNewVersion},
        {QStringLiteral("PushRejected"), Kind::PushRejected},
        {QStringLiteral("NoPermission"), Kind::NoPermission},
        {QStringLiteral("RemoteNotFound"), Kind::RemoteNotFound},
        {QStringLiteral("Conflicts"), Kind::Conflicts},
        {QStringLiteral("GitProblem"), Kind::GitProblem},
        {QStringLiteral("UnexpectedOutput"), Kind::UnexpectedOutput},
        {QStringLiteral("Unknown"), Kind::Unknown},
    };
    return kinds.value(name, Kind::Unknown);
}

Severity severityFromName(const QString &name)
{
    static const QHash<QString, Severity> levels{
        {QStringLiteral("info"), Severity::Info},
        {QStringLiteral("warning"), Severity::Warning},
        {QStringLiteral("error"), Severity::Error},
        {QStringLiteral("blocking"), Severity::Blocking},
    };
    return levels.value(name.toLower(), Severity::Error);
}

// Reads a JSON object out of the resource folder. An unreadable or broken file gives nullopt.
std::optional<QJsonObject> readObject(const QString &relativePath)
{
    const QString path = ResourcePaths::file(relativePath);
    if (path.isEmpty())
        return std::nullopt;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    return document.object();
}

QStringList stringsOf(const QJsonValue &value)
{
    QStringList list;
    for (const QJsonValue &item : value.toArray()) {
        if (item.isString())
            list.append(item.toString());
    }
    return list;
}

} // namespace

bool ErrorCatalog::load(const QString &host)
{
    return load(host.isEmpty() ? QStringList() : QStringList{host});
}

bool ErrorCatalog::load(const QStringList &hosts)
{
    Catalog fresh;
    fresh.host = hosts.value(0);
    fresh.hostName = fresh.host; // replaced below by the host file's own spelling

    const std::optional<QJsonObject> rules = readObject(QStringLiteral("hosts/rules.json"));
    if (!rules)
        return false;

    for (const QJsonValue &value : rules->value(QStringLiteral("errors")).toArray()) {
        const QJsonObject object = value.toObject();
        ErrorEntry entry;
        entry.id = object.value(QStringLiteral("id")).toString();
        if (entry.id.isEmpty())
            continue;
        entry.code = object.value(QStringLiteral("code")).toString();
        entry.kind = kindFromName(object.value(QStringLiteral("kind")).toString());
        entry.severity = severityFromName(object.value(QStringLiteral("severity")).toString());
        entry.topic = object.value(QStringLiteral("topic")).toString();
        entry.phrases = stringsOf(object.value(QStringLiteral("phrases")));
        entry.keywords = stringsOf(object.value(QStringLiteral("keywords")));

        const int order = object.value(QStringLiteral("order")).toInt();
        if (!entry.phrases.isEmpty())
            fresh.rules.append(MatchRule{entry.id, order, entry.phrases});
        fresh.byId.insert(entry.id, int(fresh.entries.size()));
        fresh.entries.append(entry);
    }

    // Each host's own wording: extra phrases for errors it words differently, and sentence overrides.
    for (const QString &host : hosts) {
        const auto hostFile = readObject(QStringLiteral("hosts/%1.json").arg(host));
        if (!hostFile)
            continue;
        QString shown = hostFile->value(QStringLiteral("displayName")).toString();
        if (shown.isEmpty())
            shown = host;
        if (host == fresh.host)
            fresh.hostName = shown;
        for (const QJsonValue &value : hostFile->value(QStringLiteral("rules")).toArray()) {
            const QJsonObject object = value.toObject();
            const QString id = object.value(QStringLiteral("id")).toString();
            const QStringList phrases = stringsOf(object.value(QStringLiteral("phrases")));
            if (id.isEmpty() || phrases.isEmpty())
                continue;
            fresh.rules.append(MatchRule{id, object.value(QStringLiteral("order")).toInt(), phrases, shown});
            // Searching should find a host phrase too, so keep it on the entry as well.
            if (const auto at = fresh.byId.constFind(id); at != fresh.byId.constEnd())
                fresh.entries[*at].phrases += phrases;
        }
        const QJsonObject wording = hostFile->value(QStringLiteral("wording")).toObject();
        for (auto it = wording.constBegin(); it != wording.constEnd(); ++it)
            fresh.hostWording[shown].insert(it.key(), it.value().toObject().toVariantMap());
    }

    std::stable_sort(fresh.rules.begin(), fresh.rules.end(),
                     [](const MatchRule &a, const MatchRule &b) { return a.order < b.order; });
    fresh.loaded = true;
    catalog() = fresh;
    return true;
}

QString ErrorCatalog::activeHost()
{
    return catalog().host;
}

const QList<ErrorEntry> &ErrorCatalog::entries()
{
    Catalog &shared = catalog();
    if (!shared.loaded)
        load(); // first use before anyone called load(): read the shipped files
    return shared.entries;
}

const ErrorEntry *ErrorCatalog::match(const QString &output, QString *hostName)
{
    if (output.trimmed().isEmpty())
        return nullptr;
    entries(); // make sure the files are read
    const QString text = output.toLower();
    for (const MatchRule &rule : catalog().rules) {
        for (const QString &phrase : rule.phrases) {
            if (text.contains(phrase)) {
                if (hostName)
                    *hostName = rule.hostName;
                return findById(rule.id);
            }
        }
    }
    return nullptr;
}

const ErrorEntry *ErrorCatalog::find(const QString &code)
{
    for (const ErrorEntry &entry : entries()) {
        if (entry.code.compare(code.trimmed(), Qt::CaseInsensitive) == 0)
            return &entry;
    }
    return nullptr;
}

const ErrorEntry *ErrorCatalog::findById(const QString &id)
{
    const QList<ErrorEntry> &all = entries();
    const auto at = catalog().byId.constFind(id);
    return at == catalog().byId.constEnd() ? nullptr : &all[*at];
}

QList<const ErrorEntry *> ErrorCatalog::search(const QString &query)
{
    const QStringList words = query.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QList<const ErrorEntry *> found;
    for (const ErrorEntry &entry : entries()) {
        const QString haystack = QStringList{entry.code, entry.id, entry.topicName(), entry.title(),
                                             entry.message(), entry.suggestion(),
                                             entry.phrases.join(QLatin1Char(' ')),
                                             entry.keywords.join(QLatin1Char(' '))}
                                     .join(QLatin1Char('\n'))
                                     .toLower();
        if (std::all_of(words.cbegin(), words.cend(), [&](const QString &word) { return haystack.contains(word); }))
            found.append(&entry);
    }
    return found;
}

UserFacingError ErrorCatalog::toError(const ErrorEntry &entry, const QVariantMap &parameters)
{
    UserFacingError error;
    error.kind = entry.kind;
    error.id = entry.id;
    error.code = entry.code;
    error.severity = entry.severity;
    error.params = parameters;
    return error;
}

QString ErrorCatalog::wording(const QString &id, const QString &field, const QVariantMap &parameters)
{
    if (id.isEmpty())
        return {};
    entries();
    // The host speaks first, but only for the sentences it actually overrides. Which host: the one
    // whose words were recognised (the "host" parameter), else the first one loaded.
    const QString hostName = parameters.value(QStringLiteral("host"), catalog().hostName).toString();
    const QHash<QString, QVariantMap> overrides = catalog().hostWording.value(hostName);
    const auto host = overrides.constFind(id);
    if (host != overrides.constEnd()) {
        const QString sentence = host->value(field).toString();
        if (!sentence.isEmpty()) {
            QVariantMap all = parameters;
            if (!all.contains(QStringLiteral("host")))
                all.insert(QStringLiteral("host"), catalog().hostName);
            QString filled = sentence;
            for (auto it = all.cbegin(); it != all.cend(); ++it)
                filled.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value().toString());
            return filled;
        }
    }
    QVariantMap all = parameters;
    if (!all.contains(QStringLiteral("host")))
        all.insert(QStringLiteral("host"), catalog().hostName);
    return L(QStringLiteral("errors.%1.%2").arg(id, field), all);
}

QString ErrorCatalog::topicName(const QString &topicId)
{
    return topicId.isEmpty() ? QString() : L(QStringLiteral("errors._topics.%1").arg(topicId));
}

QString ErrorEntry::title(const QVariantMap &parameters) const
{
    return ErrorCatalog::wording(id, QStringLiteral("title"), parameters);
}

QString ErrorEntry::message(const QVariantMap &parameters) const
{
    return ErrorCatalog::wording(id, QStringLiteral("message"), parameters);
}

QString ErrorEntry::suggestion(const QVariantMap &parameters) const
{
    return ErrorCatalog::wording(id, QStringLiteral("suggestion"), parameters);
}

QString ErrorEntry::topicName() const
{
    return ErrorCatalog::topicName(topic);
}

} // namespace gitease::core
