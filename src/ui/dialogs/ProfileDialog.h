#pragma once

#include "core/model/Presence.h"

#include <QDialog>
#include <QPixmap>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

/// "Your profile" (docs/08): the picture the team sees, the name and email snapshots are saved
/// with, and the status. Nothing changes until Save; the name and email are saved for every
/// project. Without a `backend` (no project open) only the picture and the status can change.
class ProfileDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ProfileDialog(core::IGitBackend *backend, QWidget *parent = nullptr);

    void accept() override;

private:
    /// What happens to the picture on Save.
    enum class PictureChoice { Keep, Image, GitHub, None };

    /// Picks a picture file and shows it, without saving it yet.
    void choosePicture();
    /// Shows the picture as it will be after Save, and which picture buttons make sense.
    void updatePicture();
    /// Shows what the chosen status does.
    void updateStatusHint();
    /// Applies the picture and the status; the identity is saved separately.
    void applyPictureAndStatus();
    /// Shows `text` as the reason Save did not go through.
    void showProblem(const QString &text);

    core::IGitBackend *m_backend;
    PictureChoice m_choice = PictureChoice::Keep;
    QString m_imagePath;
    QPixmap m_preview;          ///< the picture after Save; null shows the initials
    QLabel *m_picture;
    QPushButton *m_useGitHub;
    QPushButton *m_remove;
    QLineEdit *m_name;
    QLineEdit *m_email;
    QComboBox *m_status;
    QLabel *m_statusHint;
    QLabel *m_problem;
    QPushButton *m_save;
    QString m_savedName;
    QString m_savedEmail;
};

} // namespace gitease::ui
