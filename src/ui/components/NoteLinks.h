#pragma once

#include <QObject>

namespace gitease::ui {

/// Where a click on a "#file" reference in a note goes: every note card reports it here with the
/// widget it came from, and the project page that holds that widget follows it (NT-2).
class NoteLinks final : public QObject {
    Q_OBJECT
public:
    static NoteLinks &instance();

    /// A reference to `path` in a note about snapshot `snapshotId` (empty when unknown) was
    /// clicked inside `from`.
    void activate(QWidget *from, const QString &path, const QString &snapshotId);

signals:
    void activated(QWidget *from, const QString &path, const QString &snapshotId);
};

} // namespace gitease::ui
