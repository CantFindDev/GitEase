#include "core/preview/AudioPeaks.h"
#include "core/preview/MidiFile.h"
#include "core/preview/TimeZoom.h"

#include <QTest>

using namespace gitease::core;

// The audio viewer's pure parts (docs/ui/fixes/04 CV-4): waveform peaks from samples, and the
// notes of a MIDI file for the piano roll, and zooming both along time.
class TestAudioPreview : public QObject
{
    Q_OBJECT

private slots:
    void peaksFoldColumns()
    {
        const QList<float> samples{0.5f, -0.25f, 0.1f, 0.9f, -1.0f, 0.0f, 0.2f, -0.3f};
        const QList<PeakPair> peaks = peaksFor(samples, 1, 2);
        QCOMPARE(peaks.size(), 2);
        QCOMPARE(peaks.at(0), (PeakPair{-0.25f, 0.9f}));
        QCOMPARE(peaks.at(1), (PeakPair{-1.0f, 0.2f}));
    }

    void peaksMixChannelsAndClamp()
    {
        const QList<float> stereo{0.1f, -2.0f, 3.0f, 0.0f};
        const QList<PeakPair> peaks = peaksFor(stereo, 2, 1);
        QCOMPARE(peaks.at(0), (PeakPair{-1.0f, 1.0f}));
    }

    void builderAcrossBuffersMatchesOneGo()
    {
        QList<float> samples;
        for (int i = 0; i < 1000; ++i)
            samples.append(float((i % 37) - 18) / 18.0f);
        PeakBuilder builder(1000, 1, 10);
        builder.add(QSpan<const float>(samples).first(333));
        builder.add(QSpan<const float>(samples).sliced(333));
        QCOMPARE(builder.peaks(), peaksFor(samples, 1, 10));
    }

    void foldingCoarsePeaks()
    {
        const QList<PeakPair> blocks{{-0.1f, 0.2f}, {-0.5f, 0.1f}, {-0.2f, 0.9f}, {0.0f, 0.3f}};
        QCOMPARE(foldPeaks(blocks, 2), (QList<PeakPair>{{-0.5f, 0.2f}, {-0.2f, 0.9f}}));
        QCOMPARE(foldPeaks(blocks, 8).size(), 8);
        QCOMPARE(foldPeaks(blocks, 8).at(7), (PeakPair{0.0f, 0.3f}));
        QVERIFY(foldPeaks({}, 4).isEmpty());
    }

    void blocksCarryOverBufferEdges()
    {
        // A decoder's buffers rarely end on a block edge (an MP3 frame is 1152): the block cut short
        // by one buffer is finished by the next, so every block covers the same amount of sound.
        QList<float> samples;
        for (int i = 0; i < 1000; ++i)
            samples.append(float((i % 37) - 18) / 18.0f);
        PeakBlocks oneGo(16);
        oneGo.add(samples, 1);
        PeakBlocks split(16);
        split.add(QSpan<const float>(samples).first(333), 1);
        split.add(QSpan<const float>(samples).sliced(333), 1);
        QCOMPARE(split.blocks(), oneGo.blocks());
        QCOMPARE(split.frames(), 1000);
        // 1000 frames in at most 16 blocks: blocks of 64 frames, 15 full, the 40 left still open.
        QCOMPARE(split.blockFrames(), 64);
        QCOMPARE(split.blocks().size(), 15);
        QCOMPARE(split.blocks().first(), peaksFor(QSpan<const float>(samples).first(64), 1, 1).first());
        split.finish();
        QCOMPARE(split.blocks().size(), 16);
    }

    void blocksKeepEverySampleOfAShortSound()
    {
        PeakBlocks ragged(8);
        ragged.add(QList<float>{0.1f, -0.1f, 0.2f, -0.2f, 0.5f, -0.6f}, 2);
        QCOMPARE(ragged.blockFrames(), 1);
        QCOMPARE(ragged.blocks(), (QList<PeakPair>{{-0.1f, 0.1f}, {-0.2f, 0.2f}, {-0.6f, 0.5f}}));
        QCOMPARE(ragged.frames(), 3);
    }

    void foldingWiderThanTheBlocksSlopes()
    {
        const QList<PeakPair> blocks{{-0.2f, 0.2f}, {-0.6f, 0.6f}};
        const QList<PeakPair> wide = foldPeaks(blocks, 4);
        QCOMPARE(wide.first(), blocks.first());
        QCOMPARE(wide.last(), blocks.last());
        QVERIFY(wide.at(1).high > 0.2f && wide.at(1).high < wide.at(2).high && wide.at(2).high < 0.6f);
    }

    void foldingAStretchOfTheBlocks()
    {
        const QList<PeakPair> blocks{{-0.1f, 0.2f}, {-0.5f, 0.1f}, {-0.2f, 0.9f}, {0.0f, 0.3f}};
        QCOMPARE(foldPeaks(blocks, 2, 0, 4), foldPeaks(blocks, 2));
        QCOMPARE(foldPeaks(blocks, 1, 2, 4), (QList<PeakPair>{{-0.2f, 0.9f}}));
        // Zoomed past the blocks: the columns follow the stretch, and past the end stay silent.
        const QList<PeakPair> close = foldPeaks(blocks, 4, 3, 5);
        QCOMPARE(close.at(1), blocks.at(3));
        QCOMPARE(close.at(2), PeakPair{});
        QVERIFY(foldPeaks(blocks, 4, 2, 2).isEmpty());
    }

    void zoomingAlongTimeKeepsThePointUnderTheMouse()
    {
        TimeZoom zoom;
        QVERIFY(zoom.fitting());
        zoom.zoomTo(4, 0.5, 100);
        QCOMPARE(zoom.span(), 0.25);
        QCOMPARE(zoom.fractionAt(0.5), 0.5);
        zoom.zoomTo(8, 0.25, 100);
        QCOMPARE(zoom.fractionAt(0.25), 0.4375);
        QCOMPARE(zoom.acrossAt(zoom.fractionAt(0.7)), 0.7);
        // Never further out than all of it, nor closer than the most, nor past either end.
        zoom.zoomTo(1000, 0.5, 50);
        QCOMPARE(zoom.zoom(), 50.0);
        zoom.scrollBy(100);
        QCOMPARE(zoom.start() + zoom.span(), 1.0);
        zoom.zoomTo(0.5, 0.5, 50);
        QVERIFY(zoom.fitting());
        QCOMPARE(zoom.start(), 0.0);
    }

    void zoomedViewFollowsThePlayhead()
    {
        TimeZoom zoom;
        zoom.zoomTo(4, 0, 100);
        zoom.follow(0.2);
        QCOMPARE(zoom.start(), 0.0);
        zoom.follow(0.3);
        QCOMPARE(zoom.start(), 0.3);
        zoom.follow(0.95);
        QCOMPARE(zoom.start(), 0.75);
    }

    void emptyOrNonsenseIsSafe()
    {
        QVERIFY(peaksFor({}, 1, 0).isEmpty());
        QCOMPARE(peaksFor({}, 2, 3).size(), 3);
        QVERIFY(peaksFor(QList<float>{1.0f}, 0, 3).isEmpty());
    }

    void readsNotesWithTempo()
    {
        // Format 0, 96 ticks per quarter, 120 bpm then 60 bpm after one quarter:
        // C4 for one quarter (0.5 s), then E4 for one quarter at the slower tempo (1 s).
        QByteArray track;
        track += QByteArray::fromHex("00FF510307A120");   // tempo 500000
        track += QByteArray::fromHex("00903C64");         // note on C4
        track += QByteArray::fromHex("6080 3C 00");       // after 96 ticks: note off (status 80)
        track += QByteArray::fromHex("00FF51030F4240");   // tempo 1000000
        track += QByteArray::fromHex("0090 40 50");       // note on E4
        track += QByteArray::fromHex("60 40 00");         // running status, velocity 0 = off
        track += QByteArray::fromHex("00FF2F00");
        QByteArray file = QByteArray::fromHex("4D546864 00000006 0000 0001 0060");
        file += "MTrk";
        const quint32 size = quint32(track.size());
        file += char(size >> 24);
        file += char(size >> 16);
        file += char(size >> 8);
        file += char(size);
        file += track;

        const std::optional<MidiSong> song = readMidi(file);
        QVERIFY(song);
        QCOMPARE(song->trackCount, 1);
        QCOMPARE(song->notes.size(), 2);
        QCOMPARE(song->notes.at(0).pitch, 60);
        QCOMPARE(song->notes.at(0).velocity, 100);
        QCOMPARE(song->notes.at(0).start, 0.0);
        QCOMPARE(song->notes.at(0).end, 0.5);
        QCOMPARE(song->notes.at(1).pitch, 64);
        QCOMPARE(song->notes.at(1).start, 0.5);
        QCOMPARE(song->notes.at(1).end, 1.5);
        QCOMPARE(song->length, 1.5);
        QVERIFY(!song->notes.at(0).drum);
        // No time signature: one bar of 4/4, its beats following the tempo change.
        const QList<MidiBeat> beats{{0.0, 1, true}, {0.5, 1, false}, {1.5, 1, false}, {2.5, 1, false}};
        QCOMPARE(song->beats, beats);
    }

    void beatsFollowTheTimeSignature()
    {
        // 3/4 at 120 bpm, one note four quarters long: two bars of three beats.
        QByteArray track;
        track += QByteArray::fromHex("00FF580403021808"); // 3/4
        track += QByteArray::fromHex("00903C64");
        track += QByteArray::fromHex("8300 3C 00");       // after 384 ticks: off
        track += QByteArray::fromHex("00FF2F00");
        QByteArray file = QByteArray::fromHex("4D546864 00000006 0000 0001 0060");
        file += "MTrk";
        file += QByteArray::fromHex("000000") + char(track.size());
        file += track;

        const std::optional<MidiSong> song = readMidi(file);
        QVERIFY(song);
        QCOMPARE(song->length, 2.0);
        const QList<MidiBeat> beats{{0.0, 1, true}, {0.5, 1, false}, {1.0, 1, false},
                                    {1.5, 2, true}, {2.0, 2, false}, {2.5, 2, false}};
        QCOMPARE(song->beats, beats);
    }

    void pianoCuesFollowTimeAndLeaveDrumsOut()
    {
        MidiSong song;
        song.notes = {{0, 60, 100, 0.0, 0.5, false}, {0, 60, 80, 0.5, 1.0, false}, {1, 36, 90, 0.2, 0.3, true}};
        const QList<MidiCue> cues = pianoCues(song);
        const QList<MidiCue> expected{{0.0, 60, 100}, {0.5, 60, 0}, {0.5, 60, 80}, {1.0, 60, 0}};
        QCOMPARE(cues, expected);
    }

    void refusesWhatIsNotMidi()
    {
        QVERIFY(!readMidi(QByteArray("RIFF....WAVE")));
        QVERIFY(!readMidi(QByteArray::fromHex("4D546864 00000006 0000 0001")));
        QVERIFY(!readMidi(QByteArray::fromHex("4D546864 00000006 0000 0001 E728")));
    }
};

QTEST_MAIN(TestAudioPreview)
#include "tst_audiopreview.moc"
