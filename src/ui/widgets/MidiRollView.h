#pragma once

#include "core/preview/MidiFile.h"

#include <QWidget>

#include <optional>

namespace gitease::ui {

// A MIDI file before and now as two stacked piano rolls: each note a bar over time, one colour per
// track, both on the same time and pitch scale so the change is easy to spot (owner feedback
// 2026-10-01, CV-4). It does not play: Qt Multimedia has no MIDI synthesiser (Q6 default).
class MidiRollView final : public QWidget {
    Q_OBJECT
public:
    explicit MidiRollView(QWidget *parent = nullptr);

    /// Reads the MIDI files on disk; an empty path means that side does not exist.
    void showMidi(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                  const QString &afterLabel);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    /// One side: its name and its notes, or nothing when it is absent or could not be read.
    struct Side {
        QString label;
        bool present = false;
        std::optional<core::MidiSong> song;
    };

    Side m_sides[2];
};

} // namespace gitease::ui
