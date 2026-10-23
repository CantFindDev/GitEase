#include "ui/dialogs/RewindVersion.h"

#include "core/i18n/Localization.h"
#include "core/model/Snapshot.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/tutorial/TourAnchor.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>

#include <memory>
#include <utility>

namespace gitease::ui {

void confirmAndRewind(QWidget *parent, core::IGitBackend &backend, const core::Snapshot &snapshot, const QString &version,
                      UndoPresenter undo)
{
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("history.rewindWindow")),
                    core::L(QStringLiteral("history.rewindQuestion"), {{QStringLiteral("version"), version}}), QMessageBox::Cancel, parent);
    box.setInformativeText(core::L(QStringLiteral("history.rewindKept")));
    QPushButton *rewind = box.addButton(core::L(QStringLiteral("history.rewindConfirm")), QMessageBox::AcceptRole);
    markTourAnchor(rewind, QStringLiteral("dialog.ok"));
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != rewind)
        return;

    auto tips = std::make_shared<std::pair<QString, QString>>();
    core::IGitBackend *service = &backend;
    const QPointer<QWidget> guard(parent);
    whenSucceeded(parent, backend.rewindVersion(snapshot, [tips](const QString &before, const QString &after) { *tips = {before, after}; }),
                  [service, guard, tips, version, undo] {
                      if (!undo || tips->first.isEmpty())
                          return;
                      undo(core::L(QStringLiteral("history.rewound"), {{QStringLiteral("version"), version}}), [service, guard, tips, version] {
                          if (guard)
                              whenSucceeded(guard, service->undoRewind(version, tips->second, tips->first), [] {});
                      });
                  });
}

void confirmAndRewindForEveryone(QWidget *parent, core::IGitBackend &backend, const core::Snapshot &snapshot, const QString &version,
                                 UndoPresenter undo)
{
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("history.rewindOnlineWindow")),
                    core::L(QStringLiteral("history.rewindOnlineWarning"), {{QStringLiteral("version"), version}}), QMessageBox::Cancel, parent);
    box.setInformativeText(core::L(QStringLiteral("history.rewindOnlineConsequences"), {{QStringLiteral("version"), version}}));
    QPushButton *goOn = box.addButton(core::L(QStringLiteral("history.rewindOnlineContinue")), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != goOn)
        return;
    bool ok = false;
    const QString typed = QInputDialog::getText(parent, core::L(QStringLiteral("history.rewindOnlineWindow")),
                                                core::L(QStringLiteral("history.rewindOnlineConfirm"), {{QStringLiteral("version"), version}}),
                                                QLineEdit::Normal, QString(), &ok);
    if (!ok || typed.trimmed() != version)
        return;

    auto tips = std::make_shared<std::pair<QString, QString>>();
    core::IGitBackend *service = &backend;
    const QPointer<QWidget> guard(parent);
    whenSucceeded(parent,
                  backend.rewindOnlineVersion(snapshot, core::L(QStringLiteral("history.rewindOnlineReason")),
                                              [tips](const QString &before, const QString &after) { *tips = {before, after}; }),
                  [service, guard, tips, version, undo] {
                      if (!undo || tips->first.isEmpty())
                          return;
                      undo(core::L(QStringLiteral("history.rewoundOnline"), {{QStringLiteral("version"), version}}), [service, guard, tips, version] {
                          if (guard)
                              whenSucceeded(guard, service->undoRewind(version, tips->second, tips->first), [] {});
                      });
                  });
}

void confirmAndOverwriteOnline(QWidget *parent, core::IGitBackend &backend, const QString &version, bool keepOnlineSnapshots)
{
    const QString window = core::L(keepOnlineSnapshots ? QStringLiteral("project.syncMineFirstWindow") : QStringLiteral("project.replaceOnlineWindow"));
    QMessageBox box(QMessageBox::Warning, window,
                    core::L(keepOnlineSnapshots ? QStringLiteral("project.syncMineFirstWarning") : QStringLiteral("project.replaceOnlineWarning"),
                            {{QStringLiteral("version"), version}}),
                    QMessageBox::Cancel, parent);
    box.setInformativeText(core::L(keepOnlineSnapshots ? QStringLiteral("project.syncMineFirstConsequences")
                                                       : QStringLiteral("project.replaceOnlineConsequences"),
                                   {{QStringLiteral("version"), version}}));
    QPushButton *goOn = box.addButton(core::L(QStringLiteral("history.rewindOnlineContinue")), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != goOn)
        return;
    bool ok = false;
    const QString typed = QInputDialog::getText(parent, window, core::L(QStringLiteral("project.overwriteOnlineConfirm"), {{QStringLiteral("version"), version}}),
                                                QLineEdit::Normal, QString(), &ok);
    if (!ok || typed.trimmed() != version)
        return;
    whenSucceeded(parent,
                  backend.overwriteOnlineVersion(keepOnlineSnapshots, core::L(keepOnlineSnapshots ? QStringLiteral("project.syncMineFirstReason")
                                                                                                  : QStringLiteral("project.replaceOnlineReason"))),
                  [] {});
}

} // namespace gitease::ui
