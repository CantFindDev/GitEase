#pragma once

#include "core/model/BringBack.h"
#include "core/model/PutAsideEntry.h"
#include "ui/KeptWorkText.h"

#include <QDialog>
#include <QHash>

#include <functional>

class QLabel;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class SegmentedToggle;

/// "These files are changed in your folder too": one choice per clashing file (keep mine, use the
/// put-aside version, keep both), before any of them is touched.
class BringBackDialog final : public QDialog {
    Q_OBJECT
public:
    /// Brings `paths` of `entry` back (all of it when empty), asking first about any of them that
    /// are also changed in the folder. Once they are back, `undo` is offered what happened.
    static void bringBack(QWidget *parent, core::IGitBackend &backend, const core::PutAsideEntry &entry,
                          const QStringList &paths = {}, UndoPresenter undo = {});

    /// What a finished bring-back did, in one or two plain sentences for the Undo bar.
    static QString describe(const core::BringBackResult &result);

private:
    BringBackDialog(const QStringList &clashes, const QList<core::FileChange> &files, QWidget *parent);

    /// The choice picked for each clashing file.
    QHash<QString, core::ClashChoice> choices() const;
    /// Says what the current choices will do, in one or two sentences.
    void updateSummary();

    QHash<QString, SegmentedToggle *> m_toggles;
    QSet<QString> m_deleted;
    QLabel *m_summary;
};

} // namespace gitease::ui
