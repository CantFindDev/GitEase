#pragma once

#include <QDialog>
#include <QImage>
#include <QPixmap>

class QSlider;

namespace gitease::ui {

class CropCanvas;

/// Crops a profile picture (docs/08): the picture under a rounded square, the shape it is seen in;
/// drag it to move it, the slider or the scroll wheel to zoom. Gives the square kept.
class PictureCropDialog final : public QDialog {
public:
    /// Crops `image`, starting from its middle; `side` is the size of the square it gives.
    PictureCropDialog(const QImage &image, int side, QWidget *parent = nullptr);

    /// The square as chosen, `side` wide.
    QPixmap result() const;
    /// The square as chosen, in the picture's own pixels (to cut every frame of a GIF the same way).
    QRectF sourceRect() const;

    /// Asks for `image`'s crop and gives it, or a null pixmap when the person cancelled.
    static QPixmap crop(const QImage &image, int side, QWidget *parent);

private:
    CropCanvas *m_canvas;
    QSlider *m_zoom;
    int m_side;
};

} // namespace gitease::ui
