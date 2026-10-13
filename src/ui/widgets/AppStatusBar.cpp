#include "ui/components/PanelSurface.h"
#include "ui/widgets/AppStatusBar.h"
#include "core/i18n/Localization.h"

#include <QLabel>
#include <QPainter>
#include "ui/widgets/PresenceButton.h"

#include "ui/components/Feedback.h"
#include "ui/theme/Theme.h"

namespace gitease::ui {

AppStatusBar::AppStatusBar(QWidget *parent)
    : QStatusBar(parent)
    , m_versionLabel(new QLabel(this))
    , m_syncLabel(new QLabel(this))
    , m_lockLabel(new QLabel(this))
    , m_lockSeparator(new QLabel(QStringLiteral("·"), this))
    , m_activityLabel(new QLabel(this))
    , m_activityBar(new ProgressLine(this))
    , m_teamLabel(new QLabel(this))
{
    setContentsMargins(themeSpace(QStringLiteral("sm")), 0, themeSpace(QStringLiteral("sm")), 0);
    setSizeGripEnabled(false);
    m_versionLabel->setToolTip(core::L(QStringLiteral("statusBar.versionProjectYoureWorkingBranchGit")));
    m_activityLabel->setFont(themeFont(QStringLiteral("sm")));
    m_activityLabel->setForegroundRole(QPalette::PlaceholderText);
    m_activityBar->setFixedWidth(Theme::instance().size(QStringLiteral("column.size"), 96));

    addWidget(m_versionLabel);
    m_lockSeparator->setForegroundRole(QPalette::PlaceholderText);
    addWidget(m_syncLabel);
    addWidget(m_lockSeparator);
    addWidget(m_lockLabel);
    m_teamLabel->setFont(themeFont(QStringLiteral("sm")));
    m_teamLabel->setForegroundRole(QPalette::PlaceholderText);
    m_teamLabel->hide();
    addPermanentWidget(m_teamLabel);
    addPermanentWidget(m_activityBar);
    addPermanentWidget(m_activityLabel);

    clearRepository();
    setBusy(false);
}

void AppStatusBar::showRepositoryStatus(const core::RepoStatus &status, bool advanced)
{
    // The version picker at the top already says which version this is, in bigger letters. Repeating
    // it down here told the person nothing; where they are while visiting an old snapshot does.
    const bool pairing = advanced && !status.detached && !status.branch.isEmpty() && status.branch != status.versionName;
    m_versionLabel->setText(status.detached ? core::L(QStringLiteral("statusBar.viewingOldSnapshot"))
                            : pairing       ? core::L(QStringLiteral("statusBar.copyPairing"),
                                                      {{QStringLiteral("branch"), status.branch}, {QStringLiteral("version"), status.versionName}})
                                            : QString());
    m_versionLabel->setVisible(status.detached || pairing);

    if (!status.hasFirstSnapshot())
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.noSnapshotsSavedYet")));
    else if (!status.hasOnlineCopy())
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.projectNotOnlineYet")));
    else if (!status.hasUpstream())
        // The project is online; this version is the part that never went up.
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.versionNotUploadedYet")));
    else if (status.aheadCount == 0 && status.behindCount == 0)
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.upDateSinceLastSync")));
    else
        m_syncLabel->setText(core::L(QStringLiteral("statusBar.countNewOthersCountYoursUpload"), {{QStringLiteral("count"), status.behindCount}, {QStringLiteral("count2"), status.aheadCount}}));
    m_syncLabel->setVisible(true);
    updateSeparator();
}

void AppStatusBar::showPresence(const QList<core::PresenceRecord> &team)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QStringList lines;
    int online = 0;
    for (const core::PresenceRecord &person : team) {
        const core::PresenceStatus status = core::Presence::effective(person, now);
        if (status == core::PresenceStatus::Offline)
            continue;
        ++online;
        lines.append(core::L(QStringLiteral("presence.personLine"), {{QStringLiteral("name"), person.name}, {QStringLiteral("status"), presenceStatusName(status)}}));
    }
    m_teamLabel->setVisible(online > 0);
    m_teamLabel->setText(core::Ln(QStringLiteral("presence.teamOnline"), online));
    m_teamLabel->setToolTip(lines.join(QLatin1Char('\n')));
}

void AppStatusBar::showLocks(const QList<core::FileLock> &locks)
{
    qsizetype mine = 0;
    for (const core::FileLock &lock : locks) {
        if (lock.mine)
            ++mine;
    }
    m_lockLabel->setVisible(!locks.isEmpty());
    updateSeparator();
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
    m_teamLabel->hide();
    m_versionLabel->clear();
    m_syncLabel->clear();
    m_lockLabel->clear();
    m_versionLabel->setVisible(false);
    m_syncLabel->setVisible(false);
    m_lockLabel->setVisible(false);
    updateSeparator();
}

void AppStatusBar::paintEvent(QPaintEvent *event)
{
    {
        QPainter painter(this);
        paintPanelSurface(painter, rect(), QStringLiteral("color.bg.canvas"), Qt::TopEdge);
    }
    QStatusBar::paintEvent(event);
}

void AppStatusBar::setBusy(bool busy, const QString &description)
{
    m_activityLabel->setText(busy ? description : QString());
    m_activityLabel->setVisible(busy);
    m_activityBar->setVisible(busy);
    if (busy)
        m_activityBar->setProgress(-1.0);
    else
        m_activityBar->stop();
}

void AppStatusBar::updateSeparator()
{
    m_lockSeparator->setVisible(m_syncLabel->isVisibleTo(this) && m_lockLabel->isVisibleTo(this)
                                && !m_syncLabel->text().isEmpty());
}

} // namespace gitease::ui
