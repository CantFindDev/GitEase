#pragma once

#include "core/model/RepoStatus.h"

#include <QStatusBar>

class QLabel;
class QProgressBar;

namespace gitease::ui {

// Bottom bar: current version, sync state, and what GitEase is doing right now.
class AppStatusBar final : public QStatusBar {
    Q_OBJECT
public:
    explicit AppStatusBar(QWidget *parent = nullptr);

    void showRepositoryStatus(const core::RepoStatus &status);
    void clearRepository();
    void setBusy(bool busy, const QString &description = {});

private:
    QLabel *m_versionLabel;
    QLabel *m_syncLabel;
    QLabel *m_activityLabel;
    QProgressBar *m_activityBar;
};

} // namespace gitease::ui
