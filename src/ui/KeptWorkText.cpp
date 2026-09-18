#include "ui/KeptWorkText.h"

#include <QCoreApplication>

namespace gitease::ui::KeptWorkText {
namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("KeptWork", text);
}

} // namespace

QString title(const core::PutAsideEntry &entry)
{
    if (entry.kind == core::PutAsideEntry::Kind::Backup)
        return tr("Safety backup");
    if (entry.reason == QLatin1StringView("visit-edits"))
        return tr("Edits made while visiting an old snapshot");
    if (entry.reason == QLatin1StringView("manual"))
        return entry.versionName.isEmpty() ? tr("Changes you put aside")
                                           : tr("Changes you put aside in \"%1\"").arg(entry.versionName);
    return entry.versionName.isEmpty() ? tr("Unsaved work") : tr("Unsaved work from \"%1\"").arg(entry.versionName);
}

QString reason(const core::PutAsideEntry &entry)
{
    const QString &key = entry.reason;
    if (key == QLatin1StringView("switch"))
        return tr("kept when you switched versions");
    if (key == QLatin1StringView("visit"))
        return tr("kept when you visited an old snapshot");
    if (key == QLatin1StringView("visit-edits"))
        return tr("kept when you returned to the latest snapshot");
    if (key == QLatin1StringView("bring-in"))
        return tr("kept while bringing in another version");
    if (key == QLatin1StringView("bring-back"))
        return tr("kept while bringing other work back");
    if (key == QLatin1StringView("manual"))
        return tr("put aside by you");
    if (key == QLatin1StringView("discard"))
        return tr("taken before discarding changes");
    if (key == QLatin1StringView("restore"))
        return tr("taken before restoring a file");
    if (key == QLatin1StringView("console"))
        return tr("taken before running a Git command");
    if (key == QLatin1StringView("sync"))
        return tr("kept while syncing");
    if (key == QLatin1StringView("big-files"))
        return tr("kept while big files were moved to their own storage");
    if (key.startsWith(QLatin1StringView("cancel")))
        return tr("taken before going back");
    return entry.kind == core::PutAsideEntry::Kind::Backup ? tr("taken before a change") : tr("kept by GitEase");
}

} // namespace gitease::ui::KeptWorkText
