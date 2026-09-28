#include "ui/widgets/VideoCompareView.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QAudioOutput>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QSlider>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace gitease::ui {
namespace {

constexpr qint64 kStepMs = 5000;
constexpr qint64 kDriftMs = 150;

// "1:05" or "1:02:05": how long a video is, the way a player shows it.
QString clock(qint64 ms)
{
    const qint64 seconds = ms / 1000;
    const qint64 h = seconds / 3600;
    const qint64 m = seconds / 60 % 60;
    const qint64 s = seconds % 60;
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

} // namespace

VideoCompareView::VideoCompareView(QWidget *parent)
    : QWidget(parent)
    , m_audio(new QAudioOutput(this))
    , m_play(new QToolButton(this))
    , m_mute(new QToolButton(this))
    , m_position(new QSlider(Qt::Horizontal, this))
    , m_time(new QLabel(this))
{
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(core::L(QStringLiteral("videoCompare.accessibleName")));
    setUpSide(m_before);
    setUpSide(m_after);

    // Only the new video is heard: two soundtracks a moment apart are noise, not a comparison.
    m_after.player->setAudioOutput(m_audio);

    m_play->setAutoRaise(true);
    m_play->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(m_play, &QToolButton::clicked, this, &VideoCompareView::togglePlaying);

    m_mute->setAutoRaise(true);
    m_mute->setCheckable(true);
    m_mute->setIcon(themeIcon(QStringLiteral("volume")));
    m_mute->setToolTip(core::L(QStringLiteral("videoCompare.muteHint")));
    m_mute->setAccessibleName(core::L(QStringLiteral("videoCompare.mute")));
    connect(m_mute, &QToolButton::toggled, this, [this](bool muted) {
        m_audio->setMuted(muted);
        m_mute->setIcon(themeIcon(muted ? QStringLiteral("volume-off") : QStringLiteral("volume")));
    });

    m_position->setAccessibleName(core::L(QStringLiteral("videoCompare.position")));
    m_position->setToolTip(core::L(QStringLiteral("videoCompare.positionHint")));
    m_position->setSingleStep(int(kStepMs));
    m_position->setPageStep(int(kStepMs * 2));
    connect(m_position, &QSlider::sliderPressed, this, [this] { m_dragging = true; });
    connect(m_position, &QSlider::sliderReleased, this, [this] {
        m_dragging = false;
        seek(m_position->value());
    });
    // Dragging shows each frame as it passes; a click or a key moves there at once. The player's own
    // position updates are set with the signal blocked, so they never come back here.
    connect(m_position, &QSlider::valueChanged, this, [this](int value) { seek(value); });
    m_time->setForegroundRole(QPalette::PlaceholderText);
    m_time->setFont(themeMonoFont(QStringLiteral("sm")));

    auto *panes = new QHBoxLayout;
    panes->setSpacing(themeSpace(QStringLiteral("md")));
    panes->addWidget(m_before.pane, 1);
    panes->addWidget(m_after.pane, 1);

    auto *controls = new QHBoxLayout;
    controls->setSpacing(themeSpace(QStringLiteral("sm")));
    controls->addWidget(m_play);
    controls->addWidget(m_position, 1);
    controls->addWidget(m_time);
    controls->addWidget(m_mute);

    auto *layout = new QVBoxLayout(this);
    const int margin = themeSpace(QStringLiteral("md"));
    layout->setContentsMargins(margin, themeSpace(QStringLiteral("xs")), margin, margin);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(panes, 1);
    layout->addLayout(controls);

    updateControls();
}

void VideoCompareView::setUpSide(Side &side)
{
    side.pane = new QWidget(this);
    side.player = new QMediaPlayer(this);
    side.video = new QVideoWidget(side.pane);
    side.title = new QLabel(side.pane);
    side.problem = new QLabel(side.pane);
    side.player->setVideoOutput(side.video);
    side.video->setAspectRatioMode(Qt::KeepAspectRatio);
    side.video->setMinimumHeight(themeSpace(QStringLiteral("xl")) * 4);

    QFont titleFont = themeFont(QStringLiteral("md"));
    titleFont.setBold(true);
    side.title->setFont(titleFont);
    side.title->setWordWrap(true);
    side.problem->setAlignment(Qt::AlignCenter);
    side.problem->setWordWrap(true);
    side.problem->setForegroundRole(QPalette::PlaceholderText);
    side.problem->hide();

    auto *layout = new QVBoxLayout(side.pane);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addWidget(side.title);
    layout->addWidget(side.video, 1);
    layout->addWidget(side.problem, 1);

    Side *which = &side;
    connect(side.player, &QMediaPlayer::durationChanged, this, [this, which] {
        updateTitle(*which);
        updateControls();
    });
    connect(side.player, &QMediaPlayer::metaDataChanged, this, [this, which] { updateTitle(*which); });
    connect(side.player, &QMediaPlayer::playbackStateChanged, this, &VideoCompareView::updateControls);
    connect(side.player, &QMediaPlayer::positionChanged, this, [this, which] {
        if (which->player == leader()) {
            keepInStep();
            updateControls();
        }
    });
    connect(side.player, &QMediaPlayer::mediaStatusChanged, this, [which](QMediaPlayer::MediaStatus status) {
        // The first frame, rather than a black box, until somebody presses play.
        if (status == QMediaPlayer::LoadedMedia && which->player->playbackState() == QMediaPlayer::StoppedState) {
            which->player->pause();
        }
        if (status == QMediaPlayer::InvalidMedia) {
            which->problem->setText(core::L(QStringLiteral("videoCompare.cantPlay")));
            which->problem->show();
            which->video->hide();
        }
    });
    connect(side.player, &QMediaPlayer::errorOccurred, this, [which](QMediaPlayer::Error error, const QString &) {
        if (error == QMediaPlayer::NoError)
            return;
        which->problem->setText(core::L(QStringLiteral("videoCompare.cantPlay")));
        which->problem->show();
        which->video->hide();
    });
}

void VideoCompareView::showVideos(const QString &beforeFile, qint64 beforeSize, const QString &afterFile,
                                  qint64 afterSize, const QString &beforeTitle, const QString &afterTitle)
{
    stop();
    const auto load = [this](Side &side, const QString &file, qint64 bytes, const QString &title) {
        side.exists = !file.isEmpty();
        side.bytes = bytes;
        side.titleText = title;
        side.problem->hide();
        side.video->show();
        side.pane->setVisible(side.exists);
        side.player->setSource(side.exists ? QUrl::fromLocalFile(file) : QUrl());
        updateTitle(side);
    };
    // A new or deleted video has only one side, and then that side gets the whole width.
    load(m_before, beforeFile, beforeSize,
         afterFile.isEmpty() ? core::L(QStringLiteral("videoCompare.deletedVideo")) : beforeTitle);
    load(m_after, afterFile, afterSize,
         beforeFile.isEmpty() ? core::L(QStringLiteral("videoCompare.newVideo")) : afterTitle);
    m_after.player->setAudioOutput(m_after.exists ? m_audio : nullptr);
    m_before.player->setAudioOutput(m_after.exists ? nullptr : m_audio);
    updateControls();
}

void VideoCompareView::stop()
{
    for (Side *side : {&m_before, &m_after}) {
        side->player->stop();
        side->player->setSource(QUrl()); // lets go of the file, so a temporary copy can be removed
    }
}

void VideoCompareView::keyPressEvent(QKeyEvent *event)
{
    QMediaPlayer *clockPlayer = leader();
    switch (event->key()) {
    case Qt::Key_Space:
        togglePlaying();
        return;
    case Qt::Key_Left:
        seek(std::max<qint64>(0, clockPlayer->position() - kStepMs));
        return;
    case Qt::Key_Right:
        seek(std::min(clockPlayer->duration(), clockPlayer->position() + kStepMs));
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void VideoCompareView::hideEvent(QHideEvent *event)
{
    for (Side *side : {&m_before, &m_after})
        side->player->pause();
    QWidget::hideEvent(event);
}

QMediaPlayer *VideoCompareView::leader() const
{
    return m_after.exists ? m_after.player : m_before.player;
}

void VideoCompareView::togglePlaying()
{
    const bool playing = leader()->playbackState() == QMediaPlayer::PlayingState;
    for (Side *side : {&m_before, &m_after}) {
        if (!side->exists)
            continue;
        if (playing) {
            side->player->pause();
        } else {
            // Played to the end: start again from the beginning, both of them.
            if (side->player->mediaStatus() == QMediaPlayer::EndOfMedia)
                side->player->setPosition(0);
            side->player->play();
        }
    }
}

void VideoCompareView::seek(qint64 position)
{
    for (Side *side : {&m_before, &m_after}) {
        if (side->exists)
            side->player->setPosition(position);
    }
}

void VideoCompareView::keepInStep()
{
    if (!m_before.exists || !m_after.exists)
        return;
    QMediaPlayer *follower = m_before.player;
    const qint64 target = m_after.player->position();
    // Past its own end the shorter video simply stays on its last frame.
    if (target > follower->duration())
        return;
    if (std::abs(follower->position() - target) > kDriftMs)
        follower->setPosition(target);
}

void VideoCompareView::updateControls()
{
    QMediaPlayer *clockPlayer = leader();
    const bool playing = clockPlayer->playbackState() == QMediaPlayer::PlayingState;
    m_play->setIcon(themeIcon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
    m_play->setText(playing ? core::L(QStringLiteral("videoCompare.pause")) : core::L(QStringLiteral("videoCompare.play")));
    m_play->setToolTip(core::L(QStringLiteral("videoCompare.playHint")));

    const qint64 duration = std::max(m_before.exists ? m_before.player->duration() : 0,
                                     m_after.exists ? m_after.player->duration() : 0);
    const QSignalBlocker blocker(m_position);
    m_position->setRange(0, int(std::min<qint64>(duration, std::numeric_limits<int>::max())));
    if (!m_dragging)
        m_position->setValue(int(clockPlayer->position()));
    m_time->setText(clock(clockPlayer->position()) + QStringLiteral(" / ") + clock(duration));
    m_play->setEnabled(m_before.exists || m_after.exists);
}

void VideoCompareView::updateTitle(Side &side)
{
    const QLocale locale;
    QStringList facts;
    if (side.player->duration() > 0)
        facts << clock(side.player->duration());
    const QSize resolution = side.player->metaData().value(QMediaMetaData::Resolution).toSize();
    if (resolution.isValid())
        facts << core::L(QStringLiteral("videoCompare.resolution"),
                         {{QStringLiteral("width"), QString::number(resolution.width())},
                          {QStringLiteral("height"), QString::number(resolution.height())}});
    if (side.bytes >= 0)
        facts << locale.formattedDataSize(side.bytes, 1, QLocale::DataSizeTraditionalFormat);
    side.title->setText(facts.isEmpty() ? side.titleText
                                        : side.titleText + QStringLiteral("   ·   ") + facts.join(QStringLiteral(" · ")));
}

} // namespace gitease::ui
