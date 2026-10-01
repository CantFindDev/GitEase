#pragma once

#include <QByteArray>
#include <QList>

#include <optional>

namespace gitease::core {

/// One note of a MIDI file: which track, which key (0–127), and when it sounds, in seconds.
struct MidiNote {
    int track = 0;
    int pitch = 0;
    int velocity = 0;
    double start = 0;
    double end = 0;

    bool operator==(const MidiNote &) const = default;
};

/// The notes of a Standard MIDI File, for a piano roll.
struct MidiSong {
    int trackCount = 0;
    double length = 0; ///< seconds until the last note ends
    QList<MidiNote> notes;
};

/// Reads a Standard MIDI File (format 0 or 1, ticks per quarter note): note on/off pairs with
/// tempo changes applied, so times are in seconds. Nothing for data that is not a MIDI file or is
/// cut short. Pure; tested in tst_midifile.
std::optional<MidiSong> readMidi(const QByteArray &data);

} // namespace gitease::core
