#include "ui/media/PianoPlayer.h"

#include <QSignalSpy>
#include <QTest>

using namespace gitease;

/// MIDI playback as piano (Q6): the bank loads, the song plays through the default output and the
/// playhead moves, seeking holds, and the end goes back to the start. Skipped without an output.
class TestPianoPlayer : public QObject
{
    Q_OBJECT

private slots:
    void playsSeeksAndEnds()
    {
        ui::PianoPlayer player;
        core::MidiSong song;
        song.trackCount = 1;
        song.length = 1.0;
        song.notes = {{0, 60, 100, 0.0, 0.5, false}, {0, 64, 100, 0.5, 1.0, false}};
        player.setSong(song);
        QCOMPARE(player.duration(), qint64(1000));
        if (!player.available())
            QSKIP("no audio output on this machine, or it takes no format the piano can render");

        player.setVolume(0.0f);
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() > 200, 3000);

        player.pause();
        QVERIFY(!player.isPlaying());
        player.setPosition(700);
        QCOMPARE(player.position(), qint64(700));

        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(!player.isPlaying() && player.position() == 0, 6000);
    }

    void keysSoundApartFromTheSong()
    {
        ui::PianoPlayer player;
        core::MidiSong song;
        song.trackCount = 1;
        song.length = 1.0;
        song.notes = {{0, 60, 100, 0.0, 1.0, false}};
        player.setSong(song);
        player.releaseKey(60); // letting go of a key never pressed does nothing
        if (!player.available())
            QSKIP("no audio output on this machine, or it takes no format the piano can render");

        player.setVolume(0.0f);
        player.pressKey(64);
        player.pressKey(200); // not a key: ignored
        QTest::qWait(100);
        QVERIFY(!player.isPlaying());
        QCOMPARE(player.position(), qint64(0));
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(player.position() > 100, 3000);
        player.releaseKey(64);
        player.stop();
        QCOMPARE(player.position(), qint64(0));
    }
};

QTEST_MAIN(TestPianoPlayer)
#include "tst_pianoplayer.moc"
