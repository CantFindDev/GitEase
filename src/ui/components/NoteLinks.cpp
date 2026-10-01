#include "ui/components/NoteLinks.h"

namespace gitease::ui {

NoteLinks &NoteLinks::instance()
{
    static NoteLinks links;
    return links;
}

void NoteLinks::activate(QWidget *from, const QString &path, const QString &snapshotId)
{
    emit activated(from, path, snapshotId);
}

} // namespace gitease::ui
