#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

#include <optional>

namespace gitease::core {

/// What a person shows the team and how GitEase treats notifications (Discord-like, docs/08).
enum class PresenceStatus { Online, Idle, DoNotDisturb, Invisible, Offline };

/// One person's status as the online copy holds it, at refs/gitease/presence/<personal id>.
struct PresenceRecord {
    QString personalId;
    QString userId;     ///< the note userId (from the email), so notes and mentions can find them
    QString name;
    PresenceStatus status = PresenceStatus::Online;
    QDateTime updatedAt;
    QByteArray picture; ///< their profile picture as PNG, stored beside the JSON; empty when they have none
    QString sound;      ///< the file name of their sound tag beside the JSON ("sound.mp3"); empty for none
    QString soundPath;  ///< where this computer keeps a copy of that sound; filled when read, never shared

    bool operator==(const PresenceRecord &) const = default;
};

/// Reading and writing presence records, and what a record means now. Pure.
namespace Presence {

/// How often an open project tells the team the person is still there.
constexpr int kHeartbeatMinutes = 4;
/// A record older than this counts as Offline: the computer went away without saying so.
constexpr int kStaleMinutes = 12;
/// No keyboard or mouse in GitEase for this long turns Online into Idle.
constexpr int kIdleMinutes = 10;

inline constexpr QLatin1StringView kRef{"refs/gitease/presence/"};
inline constexpr QLatin1StringView kCopy{"refs/gitease/online/presence/"};
/// The record's two files: the status, and the optional profile picture.
inline constexpr QLatin1StringView kRecordFile{"presence.json"};
inline constexpr QLatin1StringView kPictureFile{"picture.png"};
/// The largest picture a record carries; a bigger one is left out rather than slowing every check.
constexpr int kPictureMaxBytes = 256 * 1024;
/// The largest sound tag a record carries (docs/08); a bigger one is left out.
constexpr int kSoundMaxBytes = 1024 * 1024;
/// The longest sound tag, in milliseconds.
constexpr int kSoundMaxMs = 4000;

/// The record's file name for a sound tag whose file ends in `suffix` ("mp3"): "sound.mp3", or empty
/// when the suffix isn't one of the sound kinds GitEase plays.
QString soundFileName(const QString &suffix);

/// "online", "idle", "dnd", "invisible", "offline", and back.
QString statusKey(PresenceStatus status);
PresenceStatus statusFromKey(const QString &key);

QByteArray serialize(const PresenceRecord &record);
std::optional<PresenceRecord> parse(const QByteArray &json);

/// What `record` shows at `now`: Offline once it is older than kStaleMinutes.
PresenceStatus effective(const PresenceRecord &record, const QDateTime &now);

/// Whether notifications (pop-ups and sounds) are allowed with `status`.
bool allowsNotifications(PresenceStatus status);

} // namespace Presence

} // namespace gitease::core
