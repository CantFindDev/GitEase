#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>

namespace gitease::ui::GifEncoder {

/// One picture of an animation and how long it shows, in milliseconds.
struct Frame {
    QImage image;
    int delayMs = 100;
};

/// The frames of the animated GIF `bytes` (each with its delay), or none when it can't be read.
QList<Frame> read(const QByteArray &bytes);
/// `frames` (all the same size) as an animated GIF that loops; empty when it can't be written.
QByteArray write(const QList<Frame> &frames);
/// Whether `bytes` start like a GIF file.
bool isGif(const QByteArray &bytes);

} // namespace gitease::ui::GifEncoder
