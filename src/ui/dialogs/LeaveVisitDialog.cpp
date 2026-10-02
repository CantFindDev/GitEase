#include "ui/dialogs/LeaveVisitDialog.h"

#include "core/i18n/Localization.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"

#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QTimer>

#include <memory>

namespace gitease::ui {

namespace {

/// The projects' folder names, quoted and joined for a sentence.
QString projectNames(const QList<core::IGitBackend *> &visiting)
{
    QStringList names;
    for (const core::IGitBackend *backend : visiting)
        names.append(core::L(QStringLiteral("leaveVisit.quoted"),
                             {{QStringLiteral("project"), QFileInfo(backend->state()->root()).fileName()}}));
    return names.join(core::L(QStringLiteral("leaveVisit.separator")));
}

} // namespace

void confirmLeavingVisits(QWidget *parent, const QList<core::IGitBackend *> &visiting, Leaving leaving,
                          std::function<void()> leave)
{
    if (visiting.isEmpty()) {
        QTimer::singleShot(0, parent, std::move(leave));
        return;
    }

    const bool quitting = leaving == Leaving::Quit;
    const QVariantMap names{{QStringLiteral("projects"), projectNames(visiting)}};
    const QString message = visiting.size() == 1 ? core::L(QStringLiteral("leaveVisit.oneProject"), names)
                                                 : core::L(QStringLiteral("leaveVisit.manyProjects"), names);
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("leaveVisit.title")), message, QMessageBox::NoButton, parent);
    box.setInformativeText(core::L(QStringLiteral("leaveVisit.why")));
    QPushButton *returnFirst = box.addButton(
        core::L(quitting ? QStringLiteral("leaveVisit.returnAndQuit") : QStringLiteral("leaveVisit.returnAndClose")),
        QMessageBox::AcceptRole);
    QPushButton *leaveAsIs = box.addButton(
        core::L(quitting ? QStringLiteral("leaveVisit.quitAnyway") : QStringLiteral("leaveVisit.closeAnyway")),
        QMessageBox::DestructiveRole);
    QPushButton *stay = box.addButton(core::L(QStringLiteral("leaveVisit.stay")), QMessageBox::RejectRole);
    box.setDefaultButton(returnFirst);
    box.setEscapeButton(stay);
    box.exec();

    if (box.clickedButton() == leaveAsIs) {
        QTimer::singleShot(0, parent, std::move(leave));
        return;
    }
    if (box.clickedButton() != returnFirst)
        return;

    auto waiting = std::make_shared<qsizetype>(visiting.size());
    auto proceed = std::make_shared<std::function<void()>>(std::move(leave));
    QPointer<QWidget> guard(parent);
    for (core::IGitBackend *backend : visiting) {
        whenSucceeded(parent, backend->returnToLatest(), [waiting, proceed, guard] {
            if (--*waiting == 0 && guard)
                (*proceed)();
        });
    }
}

} // namespace gitease::ui
