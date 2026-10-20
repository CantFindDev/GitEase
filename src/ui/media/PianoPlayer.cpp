#include "ui/media/PianoPlayer.h"

#include "core/resources/ResourcePaths.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QFile>
#include <QIODevice>
#include <QMediaDevices>
#include <QMutex>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <array>

#include "tsf.h"

namespace gitease::ui {
namespace {

/// The sample rate used when the audio output names none of its own.
constexpr int kSampleRate = 44100;
/// How long the last notes may ring after the song ends, in seconds.
constexpr double kTailSeconds = 1.5;
/// How often the playhead moves while playing, in milliseconds.
constexpr int kClockMs = 33;
/// The bank's one preset: every MIDI note plays on it.
constexpr int kPianoPreset = 0;
/// Keys a MIDI note can have.
constexpr int kKeys = 128;
/// How hard a key pressed with the mouse is struck, 0 to 1.
constexpr float kKeyVelocity = 0.8f;
/// How long the keys' output keeps running after the last key goes up, so the note rings out.
constexpr int kKeysRestMs = 4000;
/// The keys' output buffer, in milliseconds: short, so a key sounds as it is pressed.
constexpr int kKeysBufferMs = 40;

/// Bytes in one frame of `format`: a sample for each channel.
qint64 frameBytes(const QAudioFormat &format)
{
    return qint64(format.channelCount()) * (format.sampleFormat() == QAudioFormat::Float ? qint64(sizeof(float)) : qint64(sizeof(short)));
}

} // namespace

/// Renders the song on demand for the audio output's pull mode. Guarded by a mutex because the
/// output may read from its own thread while the GUI thread seeks.
class PianoPlayer::Stream final : public QIODevice {
public:
    Stream(tsf *synth, const QAudioFormat &format, PianoPlayer *owner)
        : QIODevice(owner)
        , m_synth(synth)
        , m_owner(owner)
        , m_rate(format.sampleRate())
        , m_channels(format.channelCount())
        , m_float(format.sampleFormat() == QAudioFormat::Float)
    {
        tsf_set_output(m_synth, m_channels == 1 ? TSF_MONO : TSF_STEREO_INTERLEAVED, m_rate, 0);
    }

    ~Stream() override { tsf_close(m_synth); }

    /// The notes to follow and the song's length; restarts at the beginning.
    void setSong(QList<core::MidiCue> cues, double length)
    {
        const QMutexLocker lock(&m_mutex);
        m_cues = std::move(cues);
        m_length = length;
        seekLocked(0);
    }

    /// Jumps to `ms`, sounding the keys held down there.
    void jumpTo(qint64 ms)
    {
        const QMutexLocker lock(&m_mutex);
        seekLocked(ms);
    }

    /// While resting the stream gives no sound at all, so an output that keeps reading after it
    /// was told to stop never plays the song again.
    void setResting(bool resting)
    {
        const QMutexLocker lock(&m_mutex);
        m_resting = resting;
    }

    bool isSequential() const override { return true; }

    /// One second of sound is always ready: it is made when read, until the song has played out.
    qint64 bytesAvailable() const override
    {
        return QIODevice::bytesAvailable() + qint64(m_rate) * m_channels * (m_float ? qint64(sizeof(float)) : qint64(sizeof(short)));
    }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const QMutexLocker lock(&m_mutex);
        if (m_resting)
            return 0;
        const qint64 frameBytes = qint64(m_channels) * (m_float ? qint64(sizeof(float)) : qint64(sizeof(short)));
        const qint64 frames = maxSize / frameBytes;
        const qint64 endFrame = frameAt(m_length + kTailSeconds);
        qint64 done = 0;
        while (done < frames) {
            while (m_next < m_cues.size() && frameAt(m_cues.at(m_next).time) <= m_frame) {
                const core::MidiCue &cue = m_cues.at(m_next++);
                if (cue.velocity > 0)
                    tsf_note_on(m_synth, kPianoPreset, cue.pitch, cue.velocity / 127.0f);
                else
                    tsf_note_off(m_synth, kPianoPreset, cue.pitch);
            }
            const qint64 until = m_next < m_cues.size() ? frameAt(m_cues.at(m_next).time) : endFrame;
            const qint64 chunk = until > m_frame ? std::min(until - m_frame, frames - done) : frames - done;
            char *out = data + done * frameBytes;
            if (m_float)
                tsf_render_float(m_synth, reinterpret_cast<float *>(out), int(chunk), 0);
            else
                tsf_render_short(m_synth, reinterpret_cast<short *>(out), int(chunk), 0);
            m_frame += chunk;
            done += chunk;
        }
        if (m_frame >= endFrame && !m_finished) {
            m_finished = true;
            QMetaObject::invokeMethod(m_owner, [owner = QPointer<PianoPlayer>(m_owner)] {
                if (owner)
                    owner->finish();
            }, Qt::QueuedConnection);
        }
        return done * frameBytes;
    }

    qint64 writeData(const char *, qint64) override { return -1; }

private:
    qint64 frameAt(double seconds) const { return qint64(seconds * m_rate); }

    void seekLocked(qint64 ms)
    {
        tsf_reset(m_synth);
        const double at = ms / 1000.0;
        m_frame = frameAt(at);
        m_finished = false;
        std::array<int, kKeys> held{};
        m_next = 0;
        while (m_next < m_cues.size() && m_cues.at(m_next).time < at) {
            const core::MidiCue &cue = m_cues.at(m_next++);
            held[size_t(cue.pitch & (kKeys - 1))] = cue.velocity;
        }
        for (int key = 0; key < kKeys; ++key) {
            if (held[size_t(key)] > 0)
                tsf_note_on(m_synth, kPianoPreset, key, held[size_t(key)] / 127.0f);
        }
    }

    QMutex m_mutex;
    tsf *m_synth;
    PianoPlayer *m_owner;
    const int m_rate;
    const int m_channels;
    const bool m_float;
    QList<core::MidiCue> m_cues;
    double m_length = 0;
    qsizetype m_next = 0;
    qint64 m_frame = 0;
    bool m_finished = false;
    bool m_resting = true;
};

/// Sounds the keys pressed one at a time, apart from the song, on its own copy of the bank. Never
/// runs dry: silence when no key sounds, until the owner stops its output.
class PianoPlayer::KeyStream final : public QIODevice {
public:
    KeyStream(tsf *synth, const QAudioFormat &format, PianoPlayer *owner)
        : QIODevice(owner)
        , m_synth(synth)
        , m_rate(format.sampleRate())
        , m_frameBytes(frameBytes(format))
        , m_float(format.sampleFormat() == QAudioFormat::Float)
    {
        tsf_set_output(m_synth, format.channelCount() == 1 ? TSF_MONO : TSF_STEREO_INTERLEAVED, m_rate, 0);
    }

    ~KeyStream() override { tsf_close(m_synth); }

    void press(int pitch)
    {
        const QMutexLocker lock(&m_mutex);
        tsf_note_off(m_synth, kPianoPreset, pitch);
        tsf_note_on(m_synth, kPianoPreset, pitch, kKeyVelocity);
    }

    void release(int pitch)
    {
        const QMutexLocker lock(&m_mutex);
        tsf_note_off(m_synth, kPianoPreset, pitch);
    }

    /// Cuts every key short, for when the output stops.
    void silence()
    {
        const QMutexLocker lock(&m_mutex);
        tsf_reset(m_synth);
    }

    bool isSequential() const override { return true; }

    qint64 bytesAvailable() const override { return QIODevice::bytesAvailable() + qint64(m_rate) * m_frameBytes; }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const QMutexLocker lock(&m_mutex);
        const int frames = int(maxSize / m_frameBytes);
        if (m_float)
            tsf_render_float(m_synth, reinterpret_cast<float *>(data), frames, 0);
        else
            tsf_render_short(m_synth, reinterpret_cast<short *>(data), frames, 0);
        return qint64(frames) * m_frameBytes;
    }

    qint64 writeData(const char *, qint64) override { return -1; }

private:
    QMutex m_mutex;
    tsf *m_synth;
    const int m_rate;
    const qint64 m_frameBytes;
    const bool m_float;
};

PianoPlayer::PianoPlayer(QObject *parent)
    : QObject(parent)
    , m_clock(new QTimer(this))
    , m_keysRest(new QTimer(this))
{
    m_clock->setInterval(kClockMs);
    connect(m_clock, &QTimer::timeout, this, [this] { emit positionChanged(position()); });
    m_keysRest->setSingleShot(true);
    m_keysRest->setInterval(kKeysRestMs);
    connect(m_keysRest, &QTimer::timeout, this, [this] {
        if (m_keysDown > 0 || !m_keySink)
            return;
        m_keySink->reset();
        m_keySink->stop();
        m_keys->silence();
    });
}

PianoPlayer::~PianoPlayer()
{
    if (m_sink)
        m_sink->stop();
    if (m_keySink)
        m_keySink->stop();
}

bool PianoPlayer::available()
{
    if (m_tried)
        return m_stream != nullptr;
    m_tried = true;
    QFile bank(core::ResourcePaths::file(QStringLiteral("sounds/piano.sf2")));
    if (!bank.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes = bank.readAll();
    tsf *synth = tsf_load_memory(bytes.constData(), int(bytes.size()));
    if (!synth)
        return false;
    tsf *keys = tsf_copy(synth);
    if (!keys) {
        tsf_close(synth);
        return false;
    }
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    QAudioFormat format = device.preferredFormat();
    if (format.sampleRate() <= 0)
        format.setSampleRate(kSampleRate);
    format.setChannelCount(std::clamp(format.channelCount(), 1, 2));
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format))
        format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format))
        format.setChannelCount(2);
    if (device.isNull() || !device.isFormatSupported(format)) {
        tsf_close(keys);
        tsf_close(synth);
        return false;
    }
    m_stream = new Stream(synth, format, this);
    m_stream->open(QIODevice::ReadOnly);
    m_stream->setSong(core::pianoCues(m_song), m_song.length);
    m_sink = new QAudioSink(device, format, this);
    m_sink->setVolume(m_volume);
    connect(m_sink, &QAudioSink::stateChanged, this, [this] { emit playingChanged(isPlaying()); });
    m_keys = new KeyStream(keys, format, this);
    m_keys->open(QIODevice::ReadOnly);
    m_keySink = new QAudioSink(device, format, this);
    m_keySink->setBufferSize(qsizetype(format.sampleRate()) * kKeysBufferMs / 1000 * frameBytes(format));
    m_keySink->setVolume(m_volume);
    return true;
}

void PianoPlayer::setSong(const core::MidiSong &song)
{
    stop();
    m_song = song;
    if (m_stream)
        m_stream->setSong(core::pianoCues(m_song), m_song.length);
}

void PianoPlayer::play()
{
    if (!available())
        return;
    if (isPlaying())
        return;
    const bool paused = !m_atRest && m_sink->state() == QAudio::SuspendedState;
    m_atRest = false;
    m_stream->setResting(false);
    if (paused) {
        m_sink->resume();
    } else {
        // From a stop, a seek or the end: a fresh start, so its processed time counts from m_startMs.
        if (m_sink->state() != QAudio::StoppedState) {
            m_sink->reset();
            m_sink->stop();
        }
        m_sink->start(m_stream);
    }
    m_clock->start();
}

void PianoPlayer::pause()
{
    if (m_sink && m_sink->state() == QAudio::ActiveState)
        m_sink->suspend();
    m_clock->stop();
    emit positionChanged(position());
}

void PianoPlayer::stop()
{
    setPosition(0);
}

bool PianoPlayer::isPlaying() const
{
    return !m_atRest && m_sink && m_sink->state() == QAudio::ActiveState;
}

qint64 PianoPlayer::position() const
{
    if (!m_sink || m_atRest || m_sink->state() == QAudio::StoppedState)
        return m_startMs;
    return std::min(duration(), m_startMs + m_sink->processedUSecs() / 1000);
}

qint64 PianoPlayer::duration() const
{
    return qint64(m_song.length * 1000);
}

void PianoPlayer::setPosition(qint64 ms)
{
    const bool playing = isPlaying();
    if (m_sink) {
        m_sink->reset(); // drop what is buffered rather than wait for it to play out
        m_sink->stop();
    }
    m_startMs = std::clamp<qint64>(ms, 0, duration());
    if (m_stream)
        m_stream->jumpTo(m_startMs);
    if (playing) {
        m_sink->start(m_stream);
    } else {
        m_atRest = true;
        if (m_stream)
            m_stream->setResting(true);
        m_clock->stop();
    }
    emit positionChanged(m_startMs);
}

void PianoPlayer::setVolume(float volume)
{
    m_volume = volume;
    if (m_sink)
        m_sink->setVolume(volume);
    if (m_keySink)
        m_keySink->setVolume(volume);
}

void PianoPlayer::pressKey(int pitch)
{
    if (pitch < 0 || pitch >= kKeys || !available())
        return;
    ++m_keysDown;
    m_keysRest->stop();
    m_keys->press(pitch);
    if (m_keySink->state() != QAudio::ActiveState)
        m_keySink->start(m_keys);
}

void PianoPlayer::releaseKey(int pitch)
{
    if (pitch < 0 || pitch >= kKeys || !m_keys)
        return;
    m_keys->release(pitch);
    m_keysDown = std::max(0, m_keysDown - 1);
    if (m_keysDown == 0)
        m_keysRest->start();
}

void PianoPlayer::finish()
{
    m_atRest = true;
    if (m_stream)
        m_stream->setResting(true);
    if (m_sink) {
        m_sink->reset();
        m_sink->stop();
    }
    m_clock->stop();
    m_startMs = 0;
    if (m_stream)
        m_stream->jumpTo(0);
    emit positionChanged(0);
    emit playingChanged(false);
}

} // namespace gitease::ui
