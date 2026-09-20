#include "ui/widgets/AppStatusBar.h"
#include "core/i18n/Localization.h"

#include <QLabel>
#include <QProgressBar>

namespace gitease::ui {

AppStatusBar::AppStatusBar(QWidget *parent)
    : QStatusBar(parent)
    , m_versionLabel(new QLabel(this))
    , m_syncLabel(new QLabel(this))
    , m_lockLabel(new QLabel(this))
    , m_activityLabel(new QLabel(this))
    , m_activityBar(new QProgressBar(this))
{
    m_versionLabel->setToolTip(core::L(QStringLiteral("statusBar.versionProjectYoureWorkingBranchGit")));
    m_activityBar->setRange(0, 0); // indeterminate
    m_activityBar->setMaximumWidth(120);
    m_activityBar->setMaximumHeight(fontMetrics().height());
    m_activityBar->setTextVisible(false);

    addWidget(m_versionLabel);
    addWidget(m_syncLabel);
    addWidget(m_lockLabel);
    addPermanentWidget(m_activityLabel);
    addPermanentWidget(m_activityBar);

    clearRepository();
    setBusy(false);
}

void AppStatusBar::showRepositoryStatus(const core::RepoStatus &status)
{
    if (status.detached)
        m_versionLabel->setText(core::L(QStringLiteral("statusBar.viewingOldSnapshot")));
    else
        m_versionLabel->setText(core::L(QStringLiteral("statusBar.versionVersion"), {{QStringLiteral("version"), status.versionName}}));

    if (!status.hasFirstSnapshot())
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.noSnapshotsSavedYet")));
    else if (!status.hasUpstream())
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.notSharedOnlineYet")));
    else if (status.aheadCount == 0 && status.behindCount == 0)
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.upDateSinceLastSync")));
    else
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.countNewOthersCountYoursUpload"), {{QStringLiteral("count"), status.behindCount}, {QStringLiteral("count2"), status.aheadCount}}));
    m_versionLabel->setVisible(true);
    m_syncLabel->setVisible(true);
}

void AppStatusBar::showLocks(const QList<core::FileLock> &locks)
{
    qsizetype mine = 0;
    for (const core::FileLock &lock : locks) {
        if (lock.mine)
            ++mine;
    }
    m_lockLabel->setVisible(!locks.isEmpty());
    if (locks.isEmpty()) {
        m_lockLabel->clear();
        return;
    }
    // Written out rather than left to %n: the plural forms only arrive with a translation.
    if (locks.size() == 1)
        m_lockLabel->setText(mine == 1 ? core::L(QStringLiteral("statusBar.fileReservedBy")) : core::L(QStringLiteral("statusBar.fileReservedBySomeoneElse")));
    else if (mine == 0)
        m_lockLabel->setText(core::L(QStringLiteral("statusBar.countFilesReservedByOtherPeople"), {{QStringLiteral("count"), locks.size()}}));
    else
        m_lockLabel->setText(core::L(QStringLiteral("statusBar.countFilesReservedCountBy"), {{QStringLiteral("count"), locks.size()}, {QStringLiteral("count2"), mine}}));
    m_lockLabel->setToolTip(core::L(QStringLiteral("statusBar.somebodyWorkingReservedFileAskingOthers")));
}

void AppStatusBar::clearRepository()
{
    m_versionLabel->clear();
    m_syncLabel->clear();
    m_lockLabel->clear();
    m_versionLabel->setVisible(false);
    m_syncLabel->setVisible(false);
    m_lockLabel->setVisible(false);
}

void AppStatusBar::setBusy(bool busy, const QString &description)
{
    m_activityLabel->setText(busy ? description : QString());
    m_activityLabel->setVisible(busy);
    m_activityBar->setVisible(busy);
}

} // namespace gitease::ui
