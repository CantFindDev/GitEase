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
    bool drum = false; ///< on MIDI channel 10, where keys pick drum sounds rather than pitches

    bool operator==(const MidiNote &) const = default;
};

/// A key going down or up at a moment of a song, for playing it on one instrument.
struct MidiCue {
    double time = 0; ///< seconds
    int pitch = 0;
    int velocity = 0; ///< 0 for a key going up
    bool operator==(const MidiCue &) const = default;
};

/// A beat of a song's bars, for the piano roll's ruler and grid lines.
struct MidiBeat {
    double time = 0;   ///< seconds
    int bar = 1;       ///< the bar it belongs to, counted from 1
    bool barStart = false;
    bool operator==(const MidiBeat &) const = default;
};

/// The notes of a Standard MIDI File, for a piano roll.
struct MidiSong {
    int trackCount = 0;
    double length = 0; ///< seconds until the last note ends
    QList<MidiNote> notes;
    /// Every beat of every bar up to the one the last note ends in, following the file's tempo
    /// and time signature (4/4 when it names none).
    QList<MidiBeat> beats;
};

/// Reads a Standard MIDI File (format 0 or 1, ticks per quarter note): note on/off pairs with
/// tempo changes applied, so times are in seconds. Nothing for data that is not a MIDI file or is
/// cut short. Pure; tested in tst_midifile.
std::optional<MidiSong> readMidi(const QByteArray &data);

/// Every key down and up of `song`'s notes in time order, drums left out, a key going up before
/// one going down at the same moment so repeated notes restart. What the piano playback follows.
QList<MidiCue> pianoCues(const MidiSong &song);

} // namespace gitease::core
