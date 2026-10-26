#include "ui/components/FileMenu.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/model/FileLock.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/dialogs/TextEditorDialog.h"
#include "ui/theme/Icons.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QPointer>
#include <QUrl>

namespace gitease::ui {

void addFileOpenActions(QMenu &menu, QWidget *parent, core::IGitBackend &backend, const platform::IPlatform &platform,
                        const QString &path)
{
    const QString root = backend.state() ? backend.state()->root() : QString();
    const QString absolute = root.isEmpty() || path.isEmpty() ? QString() : core::PathUtils::absolutePath(root, path);
    const bool isFile = !absolute.isEmpty() && QFileInfo(absolute).isFile();

    QAction *open = menu.addAction(themeIcon(QStringLiteral("external-link")), core::L(QStringLiteral("changes.openSelectedFile")));
    open->setEnabled(isFile);
    QPointer<QWidget> asker(parent);
    const core::RepositoryState *state = backend.state();
    QObject::connect(open, &QAction::triggered, &menu, [asker, state, absolute] { openOnDisk(asker, state, absolute); });

    QAction *editHere = menu.addAction(themeIcon(QStringLiteral("edit-file")), core::L(QStringLiteral("changes.editHereMore")));
    editHere->setToolTip(core::L(QStringLiteral("changes.editHereHint")));
    editHere->setEnabled(isFile);
    QPointer<QWidget> owner(parent);
    QObject::connect(editHere, &QAction::triggered, &menu, [owner, &backend, path] {
        if (owner)
            openInTextEditor(owner, backend, path);
    });

    QAction *reveal = menu.addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("changes.showFolder")));
    reveal->setEnabled(!absolute.isEmpty() && QFileInfo::exists(absolute));
    QObject::connect(reveal, &QAction::triggered, &menu, [&platform, absolute] { platform.revealInFileManager(absolute); });
}

void openOnDisk(QWidget *parent, const core::RepositoryState *state, const QString &absolute)
{
    if (absolute.isEmpty())
        return;
    const core::FileLock *lock = nullptr;
    if (state && state->isOpen()) {
        const QString path = QDir(state->root()).relativeFilePath(absolute);
        lock = core::lockFor(state->locks(), path);
    }
    if (lock && !lock->mine && !QFileInfo(absolute).isWritable()) {
        const QVariantMap values{{QStringLiteral("person"), lock->owner}, {QStringLiteral("file"), QFileInfo(absolute).fileName()}};
        QMessageBox box(QMessageBox::Information, core::L(QStringLiteral("reserved.open.title"), values),
                        core::L(QStringLiteral("reserved.open.body"), values), QMessageBox::NoButton, parent);
        QPushButton *dontOpen = box.addButton(core::L(QStringLiteral("reserved.open.cancel")), QMessageBox::RejectRole);
        QPushButton *openAnyway = box.addButton(core::L(QStringLiteral("reserved.open.readOnly")), QMessageBox::AcceptRole);
        box.setDefaultButton(openAnyway);
        box.setEscapeButton(dontOpen);
        box.exec();
        if (box.clickedButton() != openAnyway)
            return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(absolute));
}

void addReserveAction(QMenu &menu, const core::FileLock *lock, bool reservable, bool idle, std::function<void()> run)
{
    if (!reservable || (lock && !lock->mine))
        return;
    QAction *reserve = menu.addAction(themeIcon(lock ? QStringLiteral("unlock") : QStringLiteral("lock")),
                                      core::L(lock ? QStringLiteral("changes.giveBack") : QStringLiteral("changes.reserveFile")));
    reserve->setEnabled(idle);
    QObject::connect(reserve, &QAction::triggered, &menu, std::move(run));
}

} // namespace gitease::ui
