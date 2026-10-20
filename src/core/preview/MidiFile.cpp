#include "core/preview/MidiFile.h"

#include <QHash>

#include <algorithm>
#include <iterator>
#include <map>

namespace gitease::core {
namespace {

/// Reads bytes from a MIDI file and remembers when it ran past the end.
class Reader {
public:
    Reader(const QByteArray &data, qsizetype start, qsizetype end)
        : m_data(data)
        , m_at(start)
        , m_end(std::min(end, data.size()))
    {
    }

    bool atEnd() const { return m_at >= m_end; }
    bool failed() const { return m_failed; }
    qsizetype position() const { return m_at; }

    quint8 byte()
    {
        if (m_at >= m_end) {
            m_failed = true;
            return 0;
        }
        return quint8(m_data.at(m_at++));
    }

    quint32 bigEndian(int bytes)
    {
        quint32 value = 0;
        for (int i = 0; i < bytes; ++i)
            value = (value << 8) | byte();
        return value;
    }

    /// A variable-length quantity: seven bits per byte, the high bit saying more follow.
    quint32 variable()
    {
        quint32 value = 0;
        for (int i = 0; i < 4; ++i) {
            const quint8 next = byte();
            value = (value << 7) | (next & 0x7F);
            if (!(next & 0x80))
                return value;
        }
        m_failed = true;
        return value;
    }

    void skip(quint32 count)
    {
        if (qsizetype(count) > m_end - m_at) {
            m_failed = true;
            m_at = m_end;
            return;
        }
        m_at += count;
    }

private:
    const QByteArray &m_data;
    qsizetype m_at;
    qsizetype m_end;
    bool m_failed = false;
};

/// MIDI channel 10, counted from 0: the General MIDI drum channel.
constexpr int kDrumChannel = 9;
/// The most beats a song's grid gets, so a broken time signature cannot make millions.
constexpr qsizetype kMaxBeats = 100000;

/// A time signature: beats to a bar, and the beat's note as a power of two (2 = quarter).
struct Meter {
    int beats;
    int noteShift;
};

/// A note while it sounds, before its end has been read.
struct OpenNote {
    quint32 startTick;
    int velocity;
};

/// A note in ticks, turned into seconds once every tempo change is known.
struct TickNote {
    int track;
    int pitch;
    int velocity;
    quint32 start;
    quint32 end;
    bool drum;
};

} // namespace

std::optional<MidiSong> readMidi(const QByteArray &data)
{
    if (!data.startsWith("MThd"))
        return std::nullopt;
    Reader header(data, 4, data.size());
    const quint32 headerLength = header.bigEndian(4);
    const qsizetype tracksStart = 8 + qsizetype(headerLength);
    header.bigEndian(2);
    const int trackCount = int(header.bigEndian(2));
    const quint32 division = header.bigEndian(2);
    if (header.failed() || headerLength < 6 || (division & 0x8000) || division == 0)
        return std::nullopt;

    std::map<quint32, quint32> tempoAt{{0, 500000}};
    std::map<quint32, Meter> meterAt{{0, {4, 2}}};
    QList<TickNote> tickNotes;
    qsizetype at = tracksStart;
    int track = 0;
    for (; track < trackCount && at + 8 <= data.size(); ++track) {
        if (data.mid(at, 4) != "MTrk")
            return std::nullopt;
        Reader chunk(data, at + 4, data.size());
        const quint32 length = chunk.bigEndian(4);
        const qsizetype end = at + 8 + qsizetype(length);
        Reader events(data, at + 8, end);
        quint32 tick = 0;
        quint8 status = 0;
        QHash<int, QList<OpenNote>> open;
        while (!events.atEnd() && !events.failed()) {
            tick += events.variable();
            quint8 next = events.byte();
            if (next == 0xFF) {
                const quint8 type = events.byte();
                const quint32 size = events.variable();
                if (type == 0x51 && size == 3) {
                    tempoAt[tick] = events.bigEndian(3);
                } else if (type == 0x58 && size == 4) {
                    const int beats = events.byte();
                    const int noteShift = events.byte();
                    events.skip(2);
                    if (beats > 0 && noteShift <= 6)
                        meterAt[tick] = {beats, noteShift};
                } else
                    events.skip(size);
                if (type == 0x2F)
                    break;
                continue;
            }
            if (next == 0xF0 || next == 0xF7) {
                events.skip(events.variable());
                continue;
            }
            quint8 first;
            if (next & 0x80) {
                status = next;
                first = events.byte();
            } else {
                first = next;
            }
            const int kind = status & 0xF0;
            const int channel = status & 0x0F;
            if (kind == 0xC0 || kind == 0xD0)
                continue;
            const quint8 second = events.byte();
            if (kind != 0x80 && kind != 0x90)
                continue;
            const int key = channel * 128 + (first & 0x7F);
            if (kind == 0x90 && second > 0) {
                open[key].append({tick, second});
                continue;
            }
            QList<OpenNote> &sounding = open[key];
            if (sounding.isEmpty())
                continue;
            const OpenNote started = sounding.takeFirst();
            tickNotes.append({track, first & 0x7F, started.velocity, started.startTick, tick, channel == kDrumChannel});
        }
        if (events.failed())
            return std::nullopt;
        for (auto it = open.cbegin(); it != open.cend(); ++it) {
            for (const OpenNote &left : it.value())
                tickNotes.append({track, it.key() % 128, left.velocity, left.startTick, tick, it.key() / 128 == kDrumChannel});
        }
        at = end;
    }

    struct TempoPoint {
        quint32 tick;
        double seconds;
        quint32 microsPerQuarter;
    };
    QList<TempoPoint> tempo;
    double seconds = 0;
    quint32 lastTick = 0;
    quint32 lastTempo = 500000;
    for (const auto &[changeTick, micros] : tempoAt) {
        seconds += double(changeTick - lastTick) * lastTempo / 1e6 / division;
        tempo.append({changeTick, seconds, micros});
        lastTick = changeTick;
        lastTempo = micros;
    }
    const auto secondsAt = [&tempo, division](quint32 tick) {
        auto point = std::upper_bound(tempo.cbegin(), tempo.cend(), tick,
                                      [](quint32 value, const TempoPoint &p) { return value < p.tick; });
        --point;
        return point->seconds + double(tick - point->tick) * point->microsPerQuarter / 1e6 / division;
    };

    MidiSong song;
    song.trackCount = track;
    quint32 endTick = 0;
    for (const TickNote &note : std::as_const(tickNotes))
        endTick = std::max(endTick, note.end);
    // A new time signature takes effect at the next bar line, where a well-made file puts it anyway.
    quint32 barTick = 0;
    for (int bar = 1; barTick <= endTick && song.beats.size() < kMaxBeats; ++bar) {
        const Meter meter = std::prev(meterAt.upper_bound(barTick))->second;
        const quint32 beatTicks = std::max<quint32>(1, division * 4 >> meter.noteShift);
        for (int beat = 0; beat < meter.beats; ++beat)
            song.beats.append({secondsAt(barTick + quint32(beat) * beatTicks), bar, beat == 0});
        barTick += quint32(meter.beats) * beatTicks;
    }
    song.notes.reserve(tickNotes.size());
    for (const TickNote &note : std::as_const(tickNotes)) {
        const double start = secondsAt(note.start);
        const double end = secondsAt(note.end);
        song.notes.append({note.track, note.pitch, note.velocity, start, end, note.drum});
        song.length = std::max(song.length, end);
    }
    std::sort(song.notes.begin(), song.notes.end(), [](const MidiNote &a, const MidiNote &b) {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });
    return song;
}

QList<MidiCue> pianoCues(const MidiSong &song)
{
    QList<MidiCue> cues;
    cues.reserve(song.notes.size() * 2);
    for (const MidiNote &note : song.notes) {
        if (note.drum)
            continue;
        cues.append({note.start, note.pitch, std::max(1, note.velocity)});
        cues.append({note.end, note.pitch, 0});
    }
    std::stable_sort(cues.begin(), cues.end(), [](const MidiCue &a, const MidiCue &b) {
        return a.time != b.time ? a.time < b.time : (a.velocity == 0) > (b.velocity == 0);
    });
    return cues;
}

} // namespace gitease::core
