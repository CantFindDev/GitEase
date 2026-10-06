#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// The history lock (docs/13): who is rewriting which version's online snapshots, until when.
/// It lives at refs/gitease/lock/history online as a commit holding this record as JSON.
struct HistoryLock {
    QString ownerId;   ///< the holder's personal id
    QString ownerName;
    QString version;   ///< the version being rewritten
    QDateTime acquiredAt;
    QDateTime expiresAt;
    QString reason;

    bool isExpired(const QDateTime &now) const { return !expiresAt.isValid() || now >= expiresAt; }
    bool operator==(const HistoryLock &) const = default;
};

/// A finished rewrite of a version's online snapshots (docs/13), at refs/gitease/rewrites/<id>:
/// what every other computer needs to put its own work onto the corrected history.
struct RewriteRecord {
    QString id;
    QString version;
    QString oldTip;   ///< the version online before the rewrite
    QString newTip;   ///< the version online after it
    QHash<QString, QString> map; ///< old snapshot id → new snapshot id
    QString byName;
    QDateTime at;

    bool operator==(const RewriteRecord &) const = default;
};

/// A version renamed for everyone (docs/14), at refs/gitease/renames/<id>: every other computer
/// renames its own copy of `from` to `to` on its next check or Sync.
struct RenameRecord {
    QString id;
    QString from;
    QString to;
    QString tip;    ///< the snapshot both names pointed at when it was renamed
    QString byName;
    QDateTime at;

    bool operator==(const RenameRecord &) const = default;
};

/// Reading and writing the coordination records. Pure.
namespace Coordination {

/// How long a history lock holds before anyone may take it over (docs/13, decided Q8).
constexpr int kLockMinutes = 10;
/// How often a project with a held lock is checked, instead of the usual interval.
constexpr int kLockedPollSeconds = 10;
/// How long rewrite records are kept online before the next rewrite prunes them.
constexpr int kRecordDays = 30;

/// Where the records live online.
inline constexpr QLatin1StringView kLockRef{"refs/gitease/lock/history"};
inline constexpr QLatin1StringView kRewritesRef{"refs/gitease/rewrites/"};
inline constexpr QLatin1StringView kRenamesRef{"refs/gitease/renames/"};

/// Where fetching keeps this computer's copy of server `remote`'s records: refs/gitease/online/ for
/// "origin" (as it always was), refs/gitease/servers/<remote>/ for any other (docs/14), so two
/// servers' records never mix. Under refs/gitease/ but apart from put-aside work and backups, so
/// pruning them never reaches those.
QString copyRoot(const QString &remote);
QString lockCopy(const QString &remote);
QString rewritesCopy(const QString &remote);
QString renamesCopy(const QString &remote);
QString presenceCopy(const QString &remote);
/// The fetch lines GitEase adds to `remote.<remote>.fetch` once, so a normal fetch brings the records.
QStringList fetchRefspecs(const QString &remote);

QByteArray serializeLock(const HistoryLock &lock);
std::optional<HistoryLock> parseLock(const QByteArray &json);
QByteArray serializeRewrite(const RewriteRecord &record);
std::optional<RewriteRecord> parseRewrite(const QByteArray &json);
QByteArray serializeRename(const RenameRecord &record);
std::optional<RenameRecord> parseRename(const QByteArray &json);

/// Which of `records` this computer still has to follow, oldest first: those not in `applied`, a
/// chain (a → b, then b → c) kept in order so it ends at the last name.
QList<RenameRecord> renamesToFollow(QList<RenameRecord> records, const QStringList &applied);

} // namespace Coordination

} // namespace gitease::core
