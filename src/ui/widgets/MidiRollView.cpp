#include "ui/widgets/MidiRollView.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/media/PianoPlayer.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/AudioCompareView.h"

#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The largest MIDI file read for the roll; real songs are far smaller.
constexpr qint64 kMaxMidiBytes = 8 * 1024 * 1024;
/// The volume a new viewer starts at, in percent.
constexpr int kStartVolume = 80;

/// The song in `path`, or nothing when it cannot be read as MIDI.
std::optional<core::MidiSong> readSong(const QString &path)
{
    QFile file(path);
    if (file.size() > kMaxMidiBytes || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return core::readMidi(file.readAll());
}

} // namespace

/// The stacked piano rolls with the playhead; a click seeks.
class MidiRollView::Roll final : public QWidget {
public:
    explicit Roll(MidiRollView *view)
        : QWidget(view)
        , m_view(view)
    {
        setMinimumHeight(Theme::instance().size(QStringLiteral("audio.waveHeight"), 72) * 2);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(core::L(QStringLiteral("audio.rollName")));
    }

    void setPlayhead(qint64 ms)
    {
        m_playheadMs = ms;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Theme &theme = Theme::instance();
        const QFont small = themeFont(QStringLiteral("sm"));
        const int labelHeight = QFontMetrics(small).height() + themeSpace(QStringLiteral("xs"));

        int lowest = 127;
        int highest = 0;
        QList<int> shown;
        for (int i = 0; i < 2; ++i) {
            const Side &side = m_view->m_sides[i];
            if (!side.present)
                continue;
            shown.append(i);
            if (!side.song)
                continue;
            for (const core::MidiNote &note : side.song->notes) {
                lowest = std::min(lowest, note.pitch);
                highest = std::max(highest, note.pitch);
            }
        }
        if (shown.isEmpty())
            return;
        if (lowest > highest) {
            lowest = 60;
            highest = 72;
        }
        const double span = std::max<qint64>(m_view->spanMs(), 1) / 1000.0;
        const int playing = m_view->playingSide();
        const int rowHeight = height() / int(shown.size());
        for (int row = 0; row < shown.size(); ++row) {
            const Side &side = m_view->m_sides[shown.at(row)];
            const QRect box(0, row * rowHeight, width(), rowHeight - themeSpace(QStringLiteral("xs")));
            painter.setFont(small);
            painter.setPen(theme.color(QStringLiteral("color.text.muted")));
            QString title = side.label;
            if (side.song)
                title += QStringLiteral(" · ") + core::Ln(QStringLiteral("audio.noteCount"), int(side.song->notes.size()),
                                                          {{QStringLiteral("count"), side.song->notes.size()}});
            painter.drawText(QRect(box.left(), box.top(), box.width(), labelHeight), Qt::AlignLeft | Qt::AlignVCenter, title);
            const QRect roll = box.adjusted(0, labelHeight, 0, 0);
            painter.fillRect(roll, theme.color(QStringLiteral("color.bg.canvas")));
            if (!side.song) {
                painter.drawText(roll, Qt::AlignCenter, core::L(QStringLiteral("audio.cantRead")));
                continue;
            }
            const qreal keyHeight = qreal(roll.height()) / (highest - lowest + 1);
            const qreal faded = theme.alpha(QStringLiteral("alpha.notGotYet"), 0.55);
            painter.setPen(Qt::NoPen);
            for (const core::MidiNote &note : side.song->notes) {
                const qreal x = roll.left() + note.start / span * roll.width();
                const qreal w = std::max(1.5, (note.end - note.start) / span * roll.width());
                const qreal y = roll.bottom() - (note.pitch - lowest + 1) * keyHeight;
                QColor ink = theme.versionColor(note.track % 7);
                if (shown.at(row) != playing)
                    ink.setAlphaF(float(faded));
                painter.setBrush(ink);
                painter.drawRect(QRectF(x, y, w, std::max(1.0, keyHeight - 1)));
            }
            if (m_playheadMs > 0) {
                const qreal x = roll.left() + std::min(1.0, m_playheadMs / 1000.0 / span) * roll.width();
                painter.setPen(QPen(theme.color(QStringLiteral("color.text.primary")), 1.5));
                painter.drawLine(QPointF(x, roll.top()), QPointF(x, roll.bottom()));
                painter.setPen(Qt::NoPen);
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && width() > 0)
            m_view->seekToFraction(std::clamp(event->position().x() / width(), 0.0, 1.0));
    }

private:
    MidiRollView *m_view;
    qint64 m_playheadMs = 0;
};

MidiRollView::MidiRollView(QWidget *parent)
    : QWidget(parent)
    , m_roll(new Roll(this))
    , m_player(new PianoPlayer(this))
    , m_play(new IconButton(QStringLiteral("play"), core::L(QStringLiteral("audio.playPiano")), this, false))
    , m_stop(new IconButton(QStringLiteral("stop"), core::L(QStringLiteral("audio.stop")), this, false))
    , m_seek(new QSlider(Qt::Horizontal, this))
    , m_time(new QLabel(this))
    , m_which(new SegmentedToggle(this))
    , m_volume(new QSlider(Qt::Horizontal, this))
{
    m_player->setVolume(kStartVolume / 100.0f);
    m_volume->setRange(0, 100);
    m_volume->setValue(kStartVolume);
    m_volume->setMaximumWidth(Theme::instance().size(QStringLiteral("audio.volumeWidth"), 96));
    m_volume->setAccessibleName(core::L(QStringLiteral("audio.volume")));
    m_volume->setToolTip(core::L(QStringLiteral("audio.volume")));
    connect(m_volume, &QSlider::valueChanged, this, [this](int value) { m_player->setVolume(value / 100.0f); });
    m_seek->setRange(0, 1000);
    m_seek->setAccessibleName(core::L(QStringLiteral("audio.seek")));
    connect(m_seek, &QSlider::sliderPressed, this, [this] { m_seeking = true; });
    connect(m_seek, &QSlider::sliderReleased, this, [this] {
        m_seeking = false;
        seekToFraction(m_seek->value() / 1000.0);
    });
    m_time->setFont(themeFont(QStringLiteral("sm")));
    m_time->setForegroundRole(QPalette::PlaceholderText);
    m_which->addOption(QStringLiteral("history"), core::L(QStringLiteral("audio.before")));
    m_which->addOption(QStringLiteral("changed-files"), core::L(QStringLiteral("audio.now")));
    m_which->setToolTip(core::L(QStringLiteral("audio.whichHint")));
    m_which->setAccessibleName(core::L(QStringLiteral("audio.whichHint")));
    connect(m_which, &SegmentedToggle::currentIndexChanged, this, &MidiRollView::choosePlayingSide);
    connect(m_play, &QToolButton::clicked, this, &MidiRollView::togglePlaying);
    connect(m_stop, &QToolButton::clicked, m_player, &PianoPlayer::stop);
    connect(m_player, &PianoPlayer::positionChanged, this, [this](qint64 position) {
        m_roll->setPlayhead(position);
        updateTransport();
    });
    connect(m_player, &PianoPlayer::playingChanged, this, &MidiRollView::updateTransport);

    auto *transport = new QHBoxLayout;
    transport->setSpacing(themeSpace(QStringLiteral("sm")));
    transport->addWidget(m_play);
    transport->addWidget(m_stop);
    transport->addWidget(m_time);
    transport->addStretch(1);
    transport->addWidget(m_which);
    auto *speaker = new QLabel(this);
    speaker->setPixmap(themeIcon(QStringLiteral("volume"), QStringLiteral("color.text.muted"))
                           .pixmap(Theme::instance().size(QStringLiteral("icon.sm"), 16)));
    transport->addWidget(speaker);
    transport->addWidget(m_volume);

    auto *layout = new QVBoxLayout(this);
    const int margin = themeSpace(QStringLiteral("md"));
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_roll, 1);
    layout->addWidget(m_seek);
    layout->addLayout(transport);
}

MidiRollView::~MidiRollView()
{
    stop();
}

void MidiRollView::showMidi(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                            const QString &afterLabel)
{
    m_sides[0] = {beforeLabel.isEmpty() ? core::L(QStringLiteral("audio.before")) : beforeLabel, !beforeFile.isEmpty(),
                  beforeFile.isEmpty() ? std::nullopt : readSong(beforeFile)};
    m_sides[1] = {afterLabel.isEmpty() ? core::L(QStringLiteral("audio.now")) : afterLabel, !afterFile.isEmpty(),
                  afterFile.isEmpty() ? std::nullopt : readSong(afterFile)};
    m_which->setVisible(m_sides[0].present && m_sides[1].present);
    {
        const QSignalBlocker blocker(m_which);
        m_which->setCurrentIndex(1);
    }
    m_player->stop();
    choosePlayingSide();
    m_roll->setPlayhead(0);
    updateTransport();
}

void MidiRollView::stop()
{
    m_player->stop();
}

void MidiRollView::hideEvent(QHideEvent *event)
{
    m_player->pause();
    QWidget::hideEvent(event);
}

int MidiRollView::playingSide() const
{
    if (!m_sides[0].present)
        return 1;
    if (!m_sides[1].present)
        return 0;
    return m_which->currentIndex() == 0 ? 0 : 1;
}

void MidiRollView::choosePlayingSide()
{
    const qint64 position = m_player->position();
    const bool playing = m_player->isPlaying();
    const Side &side = m_sides[playingSide()];
    m_player->setSong(side.song.value_or(core::MidiSong()));
    m_player->setPosition(position);
    if (playing)
        m_player->play();
    m_roll->update();
    updateTransport();
}

void MidiRollView::togglePlaying()
{
    if (!m_player->isPlaying() && !m_player->available()) {
        m_pianoMissing = true;
        updateTransport();
        return;
    }
    if (m_player->isPlaying())
        m_player->pause();
    else
        m_player->play();
    updateTransport();
}

void MidiRollView::seekToFraction(double fraction)
{
    m_player->setPosition(qint64(fraction * spanMs()));
}

void MidiRollView::updateTransport()
{
    const bool playing = m_player->isPlaying();
    const bool canPlay = m_player->duration() > 0 && !m_pianoMissing;
    m_play->setEnabled(canPlay);
    m_stop->setEnabled(canPlay);
    m_seek->setEnabled(canPlay);
    m_play->setIconName(playing ? QStringLiteral("pause") : QStringLiteral("play"));
    m_play->setToolTip(core::L(m_pianoMissing ? QStringLiteral("audio.pianoMissing")
                               : playing     ? QStringLiteral("audio.pause")
                                             : QStringLiteral("audio.playPiano")));
    const qint64 span = spanMs();
    const qint64 position = m_player->position();
    if (!m_seeking)
        m_seek->setValue(span > 0 ? int(position * 1000 / span) : 0);
    m_time->setText(AudioCompareView::clock(position) + QStringLiteral(" / ") + AudioCompareView::clock(m_player->duration()));
}

qint64 MidiRollView::spanMs() const
{
    double length = 0;
    for (const Side &side : m_sides) {
        if (side.song)
            length = std::max(length, side.song->length);
    }
    return qint64(length * 1000);
}

} // namespace gitease::ui
