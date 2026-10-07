#pragma once

#include "core/lfs/LargeFileTypes.h"

#include <QDialog>
#include <QHash>

class QCheckBox;
class QLabel;
class QPushButton;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class Switch;

// "Store big files properly": tick the kinds of file that are usually big (Photoshop, video, 3D).
// Ticking one means the file itself is kept outside the history, so the project stays quick even
// after hundreds of versions of a huge file. The change is saved as its own snapshot.
class LargeFilesDialog final : public QDialog {
    Q_OBJECT
public:
    LargeFilesDialog(core::IGitBackend &backend, QWidget *parent = nullptr);

private:
    void load();
    void apply();
    void updateSummary();
    void setBusy(bool busy);

    core::IGitBackend &m_backend;
    QHash<QString, Switch *> m_boxes; // type id -> its switch
    QLabel *m_intro;
    QLabel *m_problem;
    QLabel *m_summary;
    QPushButton *m_save;
    QPushButton *m_close;
    QStringList m_tracked;   // patterns already handed to Git LFS
    bool m_available = true; // Git LFS is installed on this computer
    bool m_busy = false;
};

} // namespace gitease::ui
