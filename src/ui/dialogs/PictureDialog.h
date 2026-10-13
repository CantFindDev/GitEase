#pragma once

#include "core/model/CapybaraLook.h"

#include <QDialog>
#include <QImage>
#include <QPixmap>

class QLabel;
class QPushButton;

namespace gitease::ui {

class PictureEditor;

/// "Profile picture" (docs/08), as Discord does it: the picture big, Upload a picture… (straight on to
/// cropping it), Make a capybara… (CapybaraDialog), Adjust (crop it again) and Remove, the last two only when there is a picture, then
/// Save or Cancel. Nothing changes until Save; the profile window keeps it until its own Save.
class PictureDialog final : public QDialog {
public:
    /// Starts from `picture` (null for none), the whole `original` it was cut from when known, and `gif`
    /// when it moves. `name` and `email` draw the initials shown without a picture.
    PictureDialog(const QPixmap &picture, const QImage &original, const QByteArray &gif, const QString &name, const QString &email,
                  QWidget *parent = nullptr);

    /// The square animated GIF cut from `gif` at `source` (in its own pixels), `side` wide; frames are
    /// dropped until it fits in `maxBytes`. Empty when it can't be read or written.
    static QByteArray cropGif(const QByteArray &gif, const QRectF &source, int side, qsizetype maxBytes);

    /// The picture as saved: null when it was removed.
    QPixmap picture() const { return m_picture; }
    /// The whole picture file it was cut from, when one was uploaded here (or given).
    QImage original() const { return m_original; }
    /// The picture as the GIF that moves, or empty for a still one.
    QByteArray gif() const { return m_gif; }

private:
    /// Picks a picture file and crops it.
    void upload();
    /// Opens the capybara maker and takes what it made as the picture.
    void makeCapybara();
    /// Crops the picture again: the whole file when known, else the square itself.
    void adjust();
    /// Shows the picture and the buttons that make sense for it.
    void refresh();

    /// Cuts the picture (and every frame of a GIF) with the crop window; false when cancelled.
    bool cropFrom(const QImage &image, const QByteArray &gifSource);

    QPixmap m_picture;
    QImage m_original;
    QByteArray m_gif;        ///< the cut GIF, when the picture moves
    QByteArray m_gifSource;  ///< the whole GIF uploaded here (or the cut one given), for cutting again
    QString m_name;
    QString m_email;
    core::CapybaraLook m_capybara; ///< the one last made in this window, where the maker starts again
    PictureEditor *m_preview;
    QLabel *m_problem;
    QPushButton *m_adjust;
    QPushButton *m_remove;
};

} // namespace gitease::ui
