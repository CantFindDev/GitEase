#pragma once

#include "core/model/Presence.h"

#include <QList>
#include <QPixmap>
#include <QToolButton>

namespace gitease::ui {

/// A presence status in plain words ("Online", "Do not disturb").
QString presenceStatusName(core::PresenceStatus status);

/// This person's picture with a dot for their status and their name beside it, at the foot of the
/// rail. Its menu edits the profile, changes the status and mutes teammates of this project.
class PresenceButton final : public QToolButton {
    Q_OBJECT
public:
    explicit PresenceButton(QWidget *parent = nullptr);

    /// The project's teammates, offered in the mute menu.
    void setTeam(const QList<core::PresenceRecord> &team) { m_team = team; }

    /// Centres the picture on an icon `iconSize` wide that starts `iconLeft` in, and starts the name
    /// `textLeft` in, to line up with a button under it. By default the picture's left edge meets the
    /// rail cards' icons above.
    void lineUpWith(int iconLeft, int iconSize, int textLeft);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    /// "Edit profile…" was chosen.
    void profileRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    /// How big the picture is drawn: half again the name's line height, never under avatar.md.
    int pictureSide() const;
    /// Shows this person's picture, status dot and name.
    void showOwnStatus(core::PresenceStatus status);

    QList<core::PresenceRecord> m_team;
    QPixmap m_badge; ///< the picture with its status dot
    QString m_name;  ///< drawn shortened with "…" when the row is too narrow
    int m_iconLeft = -1; ///< -1: the rail cards' icon column
    int m_iconSize = 0;
    int m_textLeft = 0;
};

} // namespace gitease::ui
