#pragma once

#include "core/model/Presence.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QRect>

class QPainter;
class QTimer;
class QWidget;

namespace gitease::ui {

/// The profile pictures GitEase knows, by note userId: this person's own, and every teammate's
/// from their presence records (docs/08). Teammates' pictures are kept on this computer, so a
/// picture stays while its owner is offline or invisible. paintAvatar draws them; a person
/// without one keeps their initials. A picture may be an animated GIF: it moves wherever it is drawn
/// (docs/08), from one clock, repainting only the places that showed it.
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

    /// The picture in `bytes` (PNG, or a GIF that may move): its first frame, which paintAvatar animates
    /// wherever it draws it. The same bytes give the same picture. Null when it isn't a picture.
    QPixmap fromBytes(const QByteArray &bytes);
    /// What to draw for `picture` now: its current frame when it moves (and `painter`'s widget is asked
    /// to repaint `rect` when the next one is due), else `picture` itself.
    QPixmap frameFor(const QPixmap &picture, QPainter &painter, const QRectF &rect);
    /// Whether `picture` moves.
    bool isAnimated(const QPixmap &picture) const { return m_animations.contains(picture.cacheKey()); }

signals:
    void changed();

private:
    AvatarPictures();
    /// Where teammates' pictures are kept: <app data>/people/<userId>.png.
    static QString folder();
    /// Repaints every window after a picture changed.
    void announce();

    /// The frames of a moving picture and when each ends, in milliseconds from its start.
    struct Animation {
        QList<QPixmap> frames;
        QList<int> ends;
    };
    /// Repaints the places that showed a moving picture since the last frame.
    void tick();

    QHash<QString, QPixmap> m_byUserId;
    QHash<qint64, Animation> m_animations;      ///< by the first frame's cacheKey
    QHash<size_t, QPixmap> m_firstFrameByBytes; ///< by the bytes' hash, so the same GIF is read once
    QList<std::pair<QPointer<QWidget>, QRect>> m_shown; ///< where moving pictures were drawn since the last frame
    QTimer *m_clock = nullptr;
    QElapsedTimer m_started;
    QHash<QString, QByteArray> m_bytesByUserId; ///< what each teammate's record last carried, to skip unchanged ones
    mutable QHash<QString, QString> m_userIdByEmail; ///< noteUserId per email, which hashes
};

} // namespace gitease::ui
