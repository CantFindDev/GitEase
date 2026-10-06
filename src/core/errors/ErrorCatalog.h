#pragma once

#include "core/errors/UserFacingError.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace gitease::core {

// One kind of problem GitEase knows about. The definition (what it is, how loud, what to search
// for) comes from resources/hosts/rules.json; the sentences come from the language files.
struct ErrorEntry {
    QString id;                                              // "err_fileTooBig"
    QString code;                                            // "GE-411", shown so people can search it
    UserFacingError::Kind kind = UserFacingError::Kind::Unknown;
    UserFacingError::Severity severity = UserFacingError::Severity::Error;
    QString topic;                                           // topic id, e.g. "online"
    QStringList phrases;                                     // every phrase, host ones included
    QStringList keywords;                                    // extra words people might search for

    // The sentences for this entry in the active language, with `parameters` filled in.
    QString title(const QVariantMap &parameters = {}) const;
    QString message(const QVariantMap &parameters = {}) const;
    QString suggestion(const QVariantMap &parameters = {}) const;
    QString topicName() const;
};

// Every known problem, and which git or host output identifies it.
//
// Two files, on purpose (docs/09): `hosts/rules.json` defines every error and carries the phrases
// git itself prints, while `hosts/<host>.json` carries only what that one service says and may
// override a sentence it needs to word differently. Adding a hosting service is one new file and
// no new wording; adding a language is one new file and no new phrases.
class ErrorCatalog {
public:
    // Reads rules.json and each of `hosts`' own files (the first one's name is used when no host's
    // own words matched). Safe to call again to reload. Returns false when rules.json is missing or
    // broken, which leaves the catalog empty.
    static bool load(const QStringList &hosts = {QStringLiteral("github"), QStringLiteral("gitlab")});
    /// Only `host`'s own file besides rules.json (none when empty).
    static bool load(const QString &host);
    static QString activeHost();

    static const QList<ErrorEntry> &entries();

    // The first rule whose phrase appears in `output` (case-insensitive), or nullptr.
    // Rules are tried in `order`, so a service's specific wording is tested before a general phrase.
    // `hostName` gets the service whose own words matched ("GitLab"), empty when they were git's.
    static const ErrorEntry *match(const QString &output, QString *hostName = nullptr);

    static const ErrorEntry *find(const QString &code);
    static const ErrorEntry *findById(const QString &id);

    // Entries matching every word of `query` in their code, id, sentences, phrases or keywords.
    static QList<const ErrorEntry *> search(const QString &query);

    // Builds the user-facing error for an entry (without details).
    static UserFacingError toError(const ErrorEntry &entry, const QVariantMap &parameters = {});

    // One sentence for an error id: the active host's override if it has one, otherwise the
    // language files. `field` is "title", "message" or "suggestion".
    static QString wording(const QString &id, const QString &field, const QVariantMap &parameters = {});

    // The shown name of a topic id ("online" -> "Online").
    static QString topicName(const QString &topicId);
};

} // namespace gitease::core
