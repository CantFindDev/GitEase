#pragma once

#include "core/model/PutAsideEntry.h"

#include <QDialog>
#include <QHash>
#include <QList>
#include <QStringList>

class QDialogButtonBox;
class QLabel;

namespace gitease::ui {

class Switch;

/// Lining versions up (docs/03): every version with a switch, the current one always on, and what
/// will happen to them. The page runs IGitBackend::lineUpVersions with chosen().
class LineUpDialog final : public QDialog {
    Q_OBJECT
public:
    /// `versions` as the version list loaded them; `ticked` start switched on; `online` says whether
    /// they are uploaded afterwards.
    LineUpDialog(const QList<core::VersionInfo> &versions, const QString &currentVersion, const QStringList &ticked,
                 bool online, QWidget *parent = nullptr);

    /// The versions switched on, the current one first.
    QStringList chosen() const;

private:
    /// Updates the summary and the button with how many are switched on.
    void updateSummary();

    QString m_current;
    bool m_online = false;
    QList<std::pair<QString, Switch *>> m_switches;
    QLabel *m_summary;
    QDialogButtonBox *m_buttons;
};

} // namespace gitease::ui
