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
#include <QFileInfo>
#include <QMenu>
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
    QObject::connect(open, &QAction::triggered, &menu, [absolute] { QDesktopServices::openUrl(QUrl::fromLocalFile(absolute)); });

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
