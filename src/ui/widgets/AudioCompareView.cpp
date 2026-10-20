#include "ui/widgets/AudioCompareView.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QAudioFormat>
#include <QAudioOutput>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMediaPlayer>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QFileInfo>
#include <QSlider>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

/// The volume a new viewer starts at, in percent.
constexpr int kStartVolume = 80;
/// How much one notch of the wheel zooms.
constexpr qreal kWheelZoom = 1.15;
/// How far one notch of a sideways wheel moves a zoomed view, in views.
constexpr qreal kWheelScroll = 0.1;
/// The shortest stretch a zoomed view shows, in milliseconds.
constexpr qreal kClosestMs = 20;
/// The scroll bar's steps from the start of the sound to the end.
constexpr int kPanSteps = 100000;

} // namespace

/// The stacked waveforms with the playhead; a click seeks, and dragging moves the playhead with
/// the mouse and starts from where it is let go. The wheel and a pinch zoom along time around the
/// mouse, a sideways wheel (or Shift) moves along.
class AudioCompareView::Waves final : public QWidget {
public:
    explicit Waves(AudioCompareView *view)
        : QWidget(view)
        , m_view(view)
    {
        setMinimumHeight(Theme::instance().size(QStringLiteral("audio.waveHeight"), 72) * 2);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(core::L(QStringLiteral("audio.wavesName")));
    }

    void setPlayhead(qint64 ms)
    {
        m_playheadMs = ms;
        update();
    }

    /// Drops the folded waveforms, for when other files are shown.
    void forget()
    {
        for (Folded &folded : m_folded)
            folded = {};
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
        QList<int> shown;
        for (int i = 0; i < 2; ++i) {
            if (!m_view->m_sides[i].file.isEmpty())
                shown.append(i);
        }
        if (shown.isEmpty())
            return;
        const int rowHeight = height() / int(shown.size());
        const int playing = m_view->playingSide();
        const int pad = themeSpace(QStringLiteral("sm"));
        QFont factsFont = small;
        factsFont.setBold(true);
        for (int row = 0; row < shown.size(); ++row) {
            const Side &side = m_view->m_sides[shown.at(row)];
            const QRect area(0, row * rowHeight, width(), rowHeight - themeSpace(QStringLiteral("xs")));
            const QRect strip(area.left(), area.top(), area.width(), labelHeight);
            painter.fillRect(strip, theme.color(QStringLiteral("color.bg.base")));
            painter.setFont(factsFont);
            painter.setPen(theme.color(QStringLiteral("color.text.primary")));
            painter.drawText(strip.adjusted(pad, 0, -pad, 0), Qt::AlignLeft | Qt::AlignVCenter, side.label);
            const QRect wave = area.adjusted(0, labelHeight, 0, 0);
            painter.fillRect(wave, theme.color(QStringLiteral("color.bg.canvas")));
            if (side.failed) {
                painter.setFont(small);
                painter.setPen(theme.color(QStringLiteral("color.text.muted")));
                painter.drawText(wave, Qt::AlignCenter, core::L(QStringLiteral("audio.cantRead")));
                continue;
            }
            QColor ink = theme.color(QStringLiteral("color.audio.wave"));
            if (shown.at(row) != playing)
                ink.setAlphaF(float(theme.alpha(QStringLiteral("alpha.notGotYet"), 0.55)));
            // One column per device pixel, each the lowest and highest sample under it (the way
            // audiowaveform draws), at least a hairline thick so silence still shows as a line.
            const qreal ratio = devicePixelRatioF();
            const int columns = std::max(1, int(wave.width() * ratio));
            const QList<core::PeakPair> &peaks = foldedPeaks(shown.at(row), columns, m_view->m_timeZoom);
            const qreal middle = wave.top() + wave.height() / 2.0;
            const qreal half = wave.height() / 2.0 - pad;
            const qreal hairline = 0.5 / ratio;
            if (!peaks.isEmpty()) {
                QPainterPath shape;
                for (int x = 0; x < peaks.size(); ++x) {
                    const QPointF point(wave.left() + (x + 0.5) / ratio,
                                        std::min(middle - hairline, middle - peaks.at(x).high * half));
                    if (x == 0)
                        shape.moveTo(point);
                    else
                        shape.lineTo(point);
                }
                for (int x = int(peaks.size()) - 1; x >= 0; --x)
                    shape.lineTo(wave.left() + (x + 0.5) / ratio,
                                 std::max(middle + hairline, middle - peaks.at(x).low * half));
                shape.closeSubpath();
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.drawPath(shape);
            }
            const qreal across = side.durationMs > 0 ? m_view->m_timeZoom.acrossAt(std::min(1.0, double(m_playheadMs) / side.durationMs)) : -1;
            if (m_playheadMs >= 0 && across >= 0 && across <= 1) {
                const qreal x = wave.left() + across * wave.width();
                painter.setPen(QPen(theme.color(QStringLiteral("color.text.primary")), 1.5));
                painter.drawLine(QPointF(x, wave.top()), QPointF(x, wave.bottom()));
            }
            const QString facts = AudioCompareView::factsLine(side);
            if (!facts.isEmpty()) {
                painter.setFont(factsFont);
                const QRect line(wave.left(), wave.bottom() - labelHeight - pad, wave.width(), labelHeight);
                painter.setPen(theme.color(QStringLiteral("color.bg.canvas")));
                painter.drawText(line.translated(1, 1), Qt::AlignCenter, facts);
                painter.setPen(theme.color(QStringLiteral("color.text.primary")));
                painter.drawText(line, Qt::AlignCenter, facts);
            }
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || width() <= 0)
            return;
        m_view->startScrub();
        m_view->scrubTo(fractionAt(event->position().x()));
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons() & Qt::LeftButton)
            m_view->scrubTo(fractionAt(event->position().x()));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_view->scrubTo(fractionAt(event->position().x()));
        m_view->endScrub();
    }

    void wheelEvent(QWheelEvent *event) override
    {
        const QPoint delta = event->angleDelta();
        if (std::abs(delta.x()) > std::abs(delta.y()) || (event->modifiers() & Qt::ShiftModifier))
            m_view->scrollBy(-(delta.x() != 0 ? delta.x() : delta.y()) / 120.0 * kWheelScroll);
        else
            m_view->zoomBy(std::pow(kWheelZoom, delta.y() / 120.0), acrossAt(event->position().x()));
        event->accept();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::NativeGesture) {
            const auto *gesture = static_cast<QNativeGestureEvent *>(event);
            if (gesture->gestureType() == Qt::ZoomNativeGesture) {
                m_view->zoomBy(1 + gesture->value(), acrossAt(gesture->position().x()));
                return true;
            }
            if (gesture->gestureType() == Qt::SmartZoomNativeGesture) {
                m_view->setZoom(0);
                return true;
            }
        }
        return QWidget::event(event);
    }

private:
    /// How far across the view `x` is, 0 to 1.
    double acrossAt(qreal x) const { return width() > 0 ? std::clamp(x / width(), 0.0, 1.0) : 0.0; }
    /// How far through the sound the point `x` across the waveforms is, 0 to 1.
    double fractionAt(qreal x) const { return std::clamp(m_view->m_timeZoom.fractionAt(acrossAt(x)), 0.0, 1.0); }

    /// One side's peaks folded to a width, kept until more is decoded, the width changes or the
    /// view zooms or moves, so the playhead moving does not fold the whole sound again.
    struct Folded {
        qsizetype blocks = -1;
        int columns = 0;
        qreal zoom = 0;
        qreal start = -1;
        QList<core::PeakPair> peaks;
    };

    /// Side `index`'s peaks for the stretch `view` shows, folded to `columns`, from the cache when
    /// nothing changed.
    const QList<core::PeakPair> &foldedPeaks(int index, int columns, const core::TimeZoom &view)
    {
        const QList<core::PeakPair> &blocks = m_view->m_sides[index].peaks.blocks();
        Folded &folded = m_folded[index];
        if (folded.blocks != blocks.size() || folded.columns != columns || folded.zoom != view.zoom()
            || folded.start != view.start()) {
            folded.blocks = blocks.size();
            folded.columns = columns;
            folded.zoom = view.zoom();
            folded.start = view.start();
            const double count = double(blocks.size());
            folded.peaks = core::foldPeaks(blocks, columns, view.start() * count, (view.start() + view.span()) * count);
        }
        return folded.peaks;
    }

    AudioCompareView *m_view;
    qint64 m_playheadMs = -1;
    Folded m_folded[2];
};

AudioCompareView::AudioCompareView(QWidget *parent)
    : QWidget(parent)
    , m_waves(new Waves(this))
    , m_pan(new QScrollBar(Qt::Horizontal, this))
    , m_transport(new QHBoxLayout)
    , m_player(new QMediaPlayer(this))
    , m_output(new QAudioOutput(this))
    , m_play(new IconButton(QStringLiteral("play"), core::L(QStringLiteral("audio.play")), this, false))
    , m_stop(new IconButton(QStringLiteral("stop"), core::L(QStringLiteral("audio.stop")), this, false))
    , m_seek(new QSlider(Qt::Horizontal, this))
    , m_time(new QLabel(this))
    , m_which(new SegmentedToggle(this))
    , m_volume(new QSlider(Qt::Horizontal, this))
{
    m_player->setAudioOutput(m_output);
    m_pan->setAccessibleName(core::L(QStringLiteral("audio.panName")));
    m_pan->hide();
    connect(m_pan, &QScrollBar::valueChanged, this, [this](int value) {
        m_timeZoom.scrollTo(double(value) / kPanSteps);
        m_waves->update();
    });
    m_output->setVolume(kStartVolume / 100.0f);
    m_volume->setRange(0, 100);
    m_volume->setValue(kStartVolume);
    m_volume->setMaximumWidth(Theme::instance().size(QStringLiteral("audio.volumeWidth"), 96));
    m_volume->setAccessibleName(core::L(QStringLiteral("audio.volume")));
    m_volume->setToolTip(core::L(QStringLiteral("audio.volume")));
    connect(m_volume, &QSlider::valueChanged, this, [this](int value) { m_output->setVolume(value / 100.0f); });
    m_seek->setRange(0, 1000);
    m_seek->setAccessibleName(core::L(QStringLiteral("audio.seek")));
    connect(m_seek, &QSlider::sliderPressed, this, &AudioCompareView::startScrub);
    connect(m_seek, &QSlider::sliderMoved, this, [this](int value) { scrubTo(value / 1000.0); });
    connect(m_seek, &QSlider::sliderReleased, this, [this] {
        scrubTo(m_seek->value() / 1000.0);
        endScrub();
    });
    m_time->setFont(themeFont(QStringLiteral("sm")));
    m_time->setForegroundRole(QPalette::PlaceholderText);
    m_which->addOption(QStringLiteral("history"), core::L(QStringLiteral("audio.before")));
    m_which->addOption(QStringLiteral("changed-files"), core::L(QStringLiteral("audio.now")));
    m_which->setToolTip(core::L(QStringLiteral("audio.whichHint")));
    m_which->setAccessibleName(core::L(QStringLiteral("audio.whichHint")));
    connect(m_which, &SegmentedToggle::currentIndexChanged, this, &AudioCompareView::choosePlayingSide);
    connect(m_play, &QToolButton::clicked, this, &AudioCompareView::togglePlaying);
    connect(m_stop, &QToolButton::clicked, this, [this] {
        m_player->stop();
        showPlayhead(0);
        updateTransport();
    });
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        if (m_scrubMs >= 0)
            return;
        showPlayhead(position);
        updateTransport();
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, &AudioCompareView::updateTransport);
    connect(m_player, &QMediaPlayer::durationChanged, this, &AudioCompareView::updateTransport);

    QHBoxLayout *transport = m_transport;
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
    layout->addWidget(m_waves, 1);
    layout->addWidget(m_pan);
    layout->addWidget(m_seek);
    layout->addLayout(transport);
}

AudioCompareView::~AudioCompareView()
{
    stop();
}

void AudioCompareView::showAudio(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                                 const QString &afterLabel)
{
    stop();
    m_sides[0] = {};
    m_sides[1] = {};
    m_sides[0].file = beforeFile;
    m_sides[0].label = beforeLabel.isEmpty() ? core::L(QStringLiteral("audio.before")) : beforeLabel;
    m_sides[1].file = afterFile;
    m_sides[1].label = afterLabel.isEmpty() ? core::L(QStringLiteral("audio.now")) : afterLabel;
    m_waves->forget();
    m_timeZoom = {};
    for (Side &side : m_sides) {
        if (!side.file.isEmpty())
            decode(side);
    }
    const bool both = !beforeFile.isEmpty() && !afterFile.isEmpty();
    m_which->setVisible(both);
    {
        const QSignalBlocker blocker(m_which);
        m_which->setCurrentIndex(1);
    }
    choosePlayingSide(afterFile.isEmpty() ? 0 : 1);
    m_waves->setPlayhead(0);
    viewMoved();
    updateTransport();
}

void AudioCompareView::decode(Side &side)
{
    auto *decoder = new QAudioDecoder(this);
    decoder->setSource(QUrl::fromLocalFile(side.file));
    side.decoder = decoder;
    Side *target = &side;
    connect(decoder, &QAudioDecoder::bufferReady, this, [this, decoder, target] {
        const QAudioBuffer buffer = decoder->read();
        if (!buffer.isValid())
            return;
        const QAudioFormat format = buffer.format();
        const int channels = format.channelCount();
        target->channels = channels;
        target->sampleRate = format.sampleRate();
        m_samples.resize(qsizetype(buffer.frameCount()) * channels);
        const char *bytes = buffer.constData<char>();
        const int stride = format.bytesPerSample();
        for (qsizetype i = 0; i < m_samples.size(); ++i)
            m_samples[i] = format.normalizedSampleValue(bytes + i * stride);
        target->peaks.add(m_samples, channels);
        m_waves->update();
    });
    connect(decoder, &QAudioDecoder::durationChanged, this, [this, target](qint64 duration) {
        target->durationMs = duration;
        updateTransport();
    });
    connect(decoder, &QAudioDecoder::finished, this, [this, decoder, target] {
        target->peaks.finish();
        if (target->durationMs < 0 && target->sampleRate > 0)
            target->durationMs = target->peaks.frames() * 1000 / target->sampleRate;
        decoder->deleteLater();
        updateTransport();
        m_waves->update();
    });
    connect(decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), this, [this, decoder, target](QAudioDecoder::Error) {
        target->failed = true;
        decoder->deleteLater();
        m_waves->update();
    });
    decoder->start();
}

int AudioCompareView::playingSide() const
{
    if (m_sides[0].file.isEmpty())
        return 1;
    if (m_sides[1].file.isEmpty())
        return 0;
    return m_which->currentIndex() == 0 ? 0 : 1;
}

void AudioCompareView::choosePlayingSide(int)
{
    const qint64 position = m_player->position();
    const bool playing = m_player->playbackState() == QMediaPlayer::PlayingState;
    m_player->setSource(QUrl::fromLocalFile(m_sides[playingSide()].file));
    m_player->setPosition(position);
    if (playing)
        m_player->play();
    m_waves->update();
    updateTransport();
}

void AudioCompareView::togglePlaying()
{
    if (m_player->playbackState() == QMediaPlayer::PlayingState)
        m_player->pause();
    else
        m_player->play();
}

qint64 AudioCompareView::playingDuration() const
{
    return m_player->duration() > 0 ? m_player->duration() : m_sides[playingSide()].durationMs;
}

void AudioCompareView::startScrub()
{
    m_playAfterScrub = m_player->playbackState() == QMediaPlayer::PlayingState;
    if (m_playAfterScrub)
        m_player->pause();
    m_scrubMs = m_player->position();
}

void AudioCompareView::scrubTo(double fraction)
{
    if (m_scrubMs < 0)
        return;
    m_scrubMs = qint64(fraction * std::max<qint64>(0, playingDuration()));
    showPlayhead(m_scrubMs);
    updateTransport();
}

void AudioCompareView::endScrub()
{
    if (m_scrubMs < 0)
        return;
    const qint64 duration = playingDuration();
    const double fraction = duration > 0 ? double(m_scrubMs) / duration : 0;
    m_scrubMs = -1;
    seekToFraction(fraction);
    if (m_playAfterScrub)
        m_player->play();
    m_playAfterScrub = false;
    updateTransport();
}

void AudioCompareView::seekToFraction(double fraction)
{
    const qint64 duration = playingDuration();
    if (duration <= 0)
        return;
    m_player->setPosition(qint64(fraction * duration));
    showPlayhead(m_player->position());
}

void AudioCompareView::updateTransport()
{
    const bool playing = m_player->playbackState() == QMediaPlayer::PlayingState || (m_scrubMs >= 0 && m_playAfterScrub);
    m_play->setIconName(playing ? QStringLiteral("pause") : QStringLiteral("play"));
    m_play->setToolTip(core::L(playing ? QStringLiteral("audio.pause") : QStringLiteral("audio.play")));
    const Side &side = m_sides[playingSide()];
    const qint64 duration = m_player->duration() > 0 ? m_player->duration() : side.durationMs;
    const qint64 position = m_scrubMs >= 0 ? m_scrubMs : m_player->position();
    if (!m_seek->isSliderDown())
        m_seek->setValue(duration > 0 ? int(position * 1000 / duration) : 0);
    m_time->setText(clock(position) + QStringLiteral(" / ") + clock(std::max<qint64>(0, duration)));
    m_waves->update();
}

qreal AudioCompareView::currentZoom() const
{
    return m_sides[0].file.isEmpty() && m_sides[1].file.isEmpty() ? 0 : m_timeZoom.zoom();
}

void AudioCompareView::setZoom(qreal zoom)
{
    const qint64 duration = playingDuration();
    const qint64 position = m_scrubMs >= 0 ? m_scrubMs : m_player->position();
    const qreal playhead = duration > 0 ? m_timeZoom.acrossAt(double(position) / duration) : -1;
    m_timeZoom.zoomTo(zoom <= 0 ? 1 : zoom, playhead >= 0 && playhead <= 1 ? playhead : 0.5, maxZoom());
    viewMoved();
}

void AudioCompareView::setZoomControls(QWidget *controls)
{
    if (m_transport->indexOf(controls) < 0)
        m_transport->insertWidget(m_transport->indexOf(m_which), controls);
}

void AudioCompareView::zoomBy(qreal factor, qreal across)
{
    m_timeZoom.zoomTo(m_timeZoom.zoom() * factor, across, maxZoom());
    viewMoved();
}

void AudioCompareView::scrollBy(qreal views)
{
    m_timeZoom.scrollBy(views);
    viewMoved();
}

qreal AudioCompareView::maxZoom() const
{
    const qint64 longest = std::max({qint64(0), m_sides[0].durationMs, m_sides[1].durationMs});
    return std::max<qreal>(1, longest / kClosestMs);
}

void AudioCompareView::viewMoved()
{
    {
        const QSignalBlocker quiet(m_pan);
        const int page = std::max(1, int(std::round(m_timeZoom.span() * kPanSteps)));
        m_pan->setRange(0, std::max(0, kPanSteps - page));
        m_pan->setPageStep(page);
        m_pan->setSingleStep(std::max(1, page / 10));
        m_pan->setValue(int(std::round(m_timeZoom.start() * kPanSteps)));
    }
    m_pan->setVisible(!m_timeZoom.fitting());
    m_waves->update();
    emit zoomChanged();
}

void AudioCompareView::showPlayhead(qint64 ms)
{
    m_waves->setPlayhead(ms);
    const qint64 duration = playingDuration();
    if (m_timeZoom.fitting() || duration <= 0)
        return;
    const qreal start = m_timeZoom.start();
    m_timeZoom.follow(double(ms) / duration);
    if (m_timeZoom.start() != start)
        viewMoved();
}

void AudioCompareView::stop()
{
    m_player->stop();
    for (Side &side : m_sides) {
        if (side.decoder) {
            side.decoder->disconnect(this);
            side.decoder->stop();
            side.decoder->deleteLater();
        }
    }
}

void AudioCompareView::hideEvent(QHideEvent *event)
{
    m_player->pause();
    QWidget::hideEvent(event);
}

QString AudioCompareView::factsLine(const Side &side)
{
    if (side.sampleRate <= 0)
        return {};
    const QString channels = side.channels == 1 ? core::L(QStringLiteral("audio.mono"))
        : side.channels == 2                    ? core::L(QStringLiteral("audio.stereo"))
                                                : core::L(QStringLiteral("audio.channels"), {{QStringLiteral("count"), side.channels}});
    const qint64 ms = std::max<qint64>(0, side.durationMs);
    const QString time = QStringLiteral("%1:%2.%3")
                             .arg(ms / 60000, 2, 10, QLatin1Char('0'))
                             .arg((ms / 1000) % 60, 2, 10, QLatin1Char('0'))
                             .arg(ms % 1000, 3, 10, QLatin1Char('0'));
    return core::L(QStringLiteral("audio.facts"), {{QStringLiteral("kind"), QFileInfo(side.file).suffix().toUpper()},
                                                   {QStringLiteral("rate"), QString::number(side.sampleRate)},
                                                   {QStringLiteral("channels"), channels},
                                                   {QStringLiteral("time"), time}});
}

QString AudioCompareView::clock(qint64 ms)
{
    const qint64 seconds = ms / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

} // namespace gitease::ui
