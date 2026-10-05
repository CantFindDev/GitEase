#pragma once

#include "core/model/FileLock.h"
#include "core/model/Presence.h"
#include "core/model/RepoStatus.h"

#include <QStatusBar>

class QLabel;

namespace gitease::ui {

class ProgressLine;

// Bottom bar: current version, sync state, and what GitEase is doing right now.
class AppStatusBar final : public QStatusBar {
    Q_OBJECT
public:
    explicit AppStatusBar(QWidget *parent = nullptr);

    /// Advanced mode adds the pairing of the person's copy and the shared version (docs/03).
    void showRepositoryStatus(const core::RepoStatus &status, bool advanced = false);
    // "2 files reserved (1 by you)", or nothing when this project has no reservations.
    void showLocks(const QList<core::FileLock> &locks);
    /// The teammates online in this project, as "2 online" with each name and status on hover.
    void showPresence(const QList<core::PresenceRecord> &team);
    void clearRepository();
    void setBusy(bool busy, const QString &description = {});

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    /// Shows the dot between the sync words and the reservations only while both are there.
    void updateSeparator();

    QLabel *m_versionLabel;
    QLabel *m_syncLabel;
    QLabel *m_lockLabel;
    QLabel *m_lockSeparator; ///< " · " between the sync words and the reservations
    QLabel *m_activityLabel;
    ProgressLine *m_activityBar; ///< a thin moving line beside the words: what is running, not how far
    QLabel *m_teamLabel;          ///< who of the team is online, from their presence records
};

} // namespace gitease::ui
