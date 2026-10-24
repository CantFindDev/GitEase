#pragma once

#include "core/safety/SecretScan.h"

#include <QDialog>

namespace gitease::ui {

// "This looks like a password or a key." Shown before a snapshot is saved with files that seem to
// hold one, saying why sharing it is dangerous and offering to leave those files out of the snapshot.
class SecretWarningDialog final : public QDialog {
    Q_OBJECT
public:
    enum class Choice {
        GoBack,     // save nothing yet
        LeaveOut,   // save the other files only
        SaveAnyway, // save every ticked file
    };

    // Shows the warning for `findings` (from core::SecretScan) and returns what the person chose.
    // `othersLeft` is false when every ticked file holds a secret, so leaving them out saves nothing.
    static Choice ask(const QList<core::SecretFinding> &findings, bool othersLeft, QWidget *parent);

    // The warning itself, for ask() and for pictures of the interface.
    SecretWarningDialog(const QList<core::SecretFinding> &findings, bool othersLeft, QWidget *parent);

private:
    Choice m_choice = Choice::GoBack;
};

} // namespace gitease::ui
