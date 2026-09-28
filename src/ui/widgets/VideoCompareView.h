#pragma once

#include <QWidget>

class QAudioOutput;
class QLabel;
class QMediaPlayer;
class QSlider;
class QToolButton;
class QVideoWidget;

namespace gitease::ui {

// Two videos compared: the old one and the new one side by side, played, paused and moved
// through together with one set of controls, so the same moment of both is always on screen.
class VideoCompareView final : public QWidget {
    Q_OBJECT
public:
    explicit VideoCompareView(QWidget *parent = nullptr);

    // An empty file means that side doesn't exist (new or deleted video). Sizes are in bytes.
    void showVideos(const QString &beforeFile, qint64 beforeSize, const QString &afterFile, qint64 afterSize,
                    const QString &beforeTitle, const QString &afterTitle);
    // Stops both videos and lets go of their files, for when the preview moves on to something else.
    void stop();

protected:
    // Space plays or pauses; the arrow keys move five seconds.
    void keyPressEvent(QKeyEvent *event) override;
    // A video nobody can see does not keep playing.
    void hideEvent(QHideEvent *event) override;

private:
    struct Side {
        QMediaPlayer *player = nullptr;
        QVideoWidget *video = nullptr;
        QLabel *title = nullptr;
        QLabel *problem = nullptr;
        QWidget *pane = nullptr;
        QString titleText;
        qint64 bytes = -1;
        bool exists = false;
    };

    // Builds one side's title, picture and the sentence shown when it can't be played.
    void setUpSide(Side &side);
    // The side whose clock the slider follows: the new video when there is one.
    QMediaPlayer *leader() const;
    // Plays or pauses both sides.
    void togglePlaying();
    // Moves both sides to `position` milliseconds.
    void seek(qint64 position);
    // Brings the follower back in line when it drifts from the leader.
    void keepInStep();
    // The button, the slider and the time label, from the leader's state.
    void updateControls();
    // The side's title with its length and picture size, once the player knows them.
    void updateTitle(Side &side);

    Side m_before;
    Side m_after;
    QAudioOutput *m_audio;
    QToolButton *m_play;
    QToolButton *m_mute;
    QSlider *m_position;
    QLabel *m_time;
    bool m_dragging = false;
};

} // namespace gitease::ui
