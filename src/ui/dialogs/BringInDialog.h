#pragma once

#include <QDialog>

class QDialogButtonBox;
class QLabel;
class QListWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

// Shows what bringing another version into the current one would do, and asks to confirm.
class BringInDialog final : public QDialog {
    Q_OBJECT
public:
    /// `version` is what to bring in (a version, or "<remote>:<version>" from another server);
    /// `shownName` is how it is named here ("GitLab's main"), `version` itself when empty.
    BringInDialog(core::IGitBackend &backend, const QString &version, const QString &currentVersion,
                  QWidget *parent = nullptr, const QString &shownName = {});

private:
    QLabel *m_summary;
    QListWidget *m_snapshots;
    QDialogButtonBox *m_buttons;
};

} // namespace gitease::ui
