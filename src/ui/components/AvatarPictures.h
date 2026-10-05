#pragma once

#include "core/model/Presence.h"

#include <QHash>
#include <QObject>
#include <QPixmap>

namespace gitease::ui {

/// The profile pictures GitEase knows, by note userId: this person's own, and every teammate's
/// from their presence records (docs/08). Teammates' pictures are kept on this computer, so a
/// picture stays while its owner is offline or invisible. paintAvatar draws them; a person
/// without one keeps their initials.
class AvatarPictures final : public QObject {
    Q_OBJECT
public:
    static AvatarPictures &instance();

    /// The picture of the person with `email`, or a null pixmap. Cheap enough to call while painting.
    QPixmap forEmail(const QString &email) const;
    /// Sets the picture of the person with note userId `userId`; a null pixmap removes it.
    /// `keep` writes it to disk so it is there next launch (teammates; this person's own is not).
    void set(const QString &userId, const QPixmap &picture, bool keep);
    /// Takes the pictures from `team`'s presence records: a record without a picture removes that
    /// person's, while someone with no record keeps the last one seen.
    void takeFrom(const QList<core::PresenceRecord> &team);

signals:
    void changed();

private:
    AvatarPictures();
    /// Where teammates' pictures are kept: <app data>/people/<userId>.png.
    static QString folder();
    /// Repaints every window after a picture changed.
    void announce();

    QHash<QString, QPixmap> m_byUserId;
    QHash<QString, QByteArray> m_bytesByUserId; ///< what each teammate's record last carried, to skip unchanged ones
    mutable QHash<QString, QString> m_userIdByEmail; ///< noteUserId per email, which hashes
};

} // namespace gitease::ui
