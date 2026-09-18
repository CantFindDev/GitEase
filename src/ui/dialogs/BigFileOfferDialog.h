#pragma once

#include "core/lfs/BigFiles.h"

#include <QDialog>

class QLabel;
class QPushButton;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

// "This file is too big to store the normal way." Offered in two moments: before a snapshot is
// saved (nothing has happened yet, so the setting alone is enough) and after the online service
// refused the upload (the file is already inside snapshots, so those have to be converted too).
// Never mentions Git LFS: it is "stored alongside the project".
class BigFileOfferDialog final : public QDialog {
    Q_OBJECT
public:
    enum class Moment {
        BeforeSaving,  // the files are about to go into a snapshot
        AfterRefused,  // the upload was refused because they already are in one
    };

    // Shows the offer and does the work if the person accepts. True means the files are stored
    // separately now and the caller can carry on (save the snapshot, try the upload again).
    static bool offer(core::IGitBackend &backend, Moment moment, const core::BigFileFix &fix,
                      QWidget *parent);

private:
    BigFileOfferDialog(core::IGitBackend &backend, Moment moment, core::BigFileFix fix,
                       QWidget *parent);

    void apply();
    void setBusy(bool busy);

    core::IGitBackend &m_backend;
    Moment m_moment;
    core::BigFileFix m_fix;
    QLabel *m_problem;
    QPushButton *m_store;
    QPushButton *m_notNow;
};

} // namespace gitease::ui
