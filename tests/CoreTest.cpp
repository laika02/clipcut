// Edit model and export planning: pure logic, no media tools needed.
#include <QtTest>
#include "core/Edit.hpp"
#include "export/Export.hpp"
using namespace clipcut;

namespace {
Time s(double value) { return fromSeconds(value); }
Source source(double duration = 10, int tracks = 2) {
    Source result;
    result.path = "source.mkv";
    result.videoCodec = "h264";
    result.width = 1920; result.height = 1080; result.videoIndex = 0; result.fpsNum = 30; result.fpsDen = 1;
    result.duration = s(duration);
    for (int i = 0; i < tracks; ++i) {
        AudioTrack track; track.streamIndex = i + 1; track.containerId = i + 1; track.codec = "aac"; track.channels = 2; track.sampleRate = 48000;
        result.audio.append(track);
    }
    return result;
}
}

class CoreTest : public QObject {
    Q_OBJECT
private slots:
    void normalizeMergesAndSorts() {
        const auto result = normalize({{s(5), s(6)}, {s(1), s(2)}, {s(1.5), s(3)}, {s(4), s(4)}});
        QCOMPARE(result, (QList<Interval>{{s(1), s(3)}, {s(5), s(6)}}));
    }
    void keptRespectsTrimAndDeletes() {
        auto edits = initialEdits(source());
        edits.trim = {s(1), s(9)};
        edits.deletes = {{s(0), s(2)}, {s(4), s(5)}, {s(8.5), s(12)}};
        QCOMPARE(kept(edits), (QList<Interval>{{s(2), s(4)}, {s(5), s(8.5)}}));
        QCOMPARE(keptDuration(edits), s(5.5));
        QVERIFY(temporalEdits(source(), edits));
        QVERIFY(!temporalEdits(source(), initialEdits(source())));
    }
    void timeMappingRoundTrips() {
        auto edits = initialEdits(source());
        edits.deletes = {{s(2), s(3)}, {s(6), s(7)}};
        QCOMPARE(sourceToOutput(edits, s(2.5)), s(2));
        QCOMPARE(sourceToOutput(edits, s(4)), s(3));
        QCOMPARE(sourceToOutput(edits, s(8)), s(6));
        for (double t : {0.0, 1.0, 3.5, 7.25}) QCOMPARE(sourceToOutput(edits, outputToSource(edits, s(t))), s(t));
    }
    void mergeRegionsKeepsSelectionAndMarkers() {
        QList<Interval> regions{{s(1), s(3)}, {s(2), s(4)}, {s(6), s(6)}};
        const int selected = mergeRegions(regions, 1);
        QCOMPARE(regions, (QList<Interval>{{s(1), s(4)}, {s(6), s(6)}}));
        QCOMPARE(selected, 0);
    }
    void mutedClipsToRange() {
        auto edits = initialEdits(source());
        edits.mutes[1] = {{s(1), s(3)}, {s(5), s(9)}};
        QCOMPARE(muted(edits, 1, {s(2), s(6)}), (QList<Interval>{{s(2), s(3)}, {s(5), s(6)}}));
        QVERIFY(muted(edits, 0, {s(0), s(10)}).isEmpty());
    }
    void cropIsConstrainedAndEven() {
        const auto crop = constrainedCrop({-5, 7, 5000, 301}, {1920, 1080});
        QVERIFY(crop.x() >= 0 && crop.right() < 1920 && crop.bottom() < 1080);
        QCOMPARE(crop.width() % 2, 0);
        QCOMPARE(crop.height() % 2, 0);
    }
    void historyUndoRedo() {
        History history;
        auto edits = initialEdits(source());
        history.reset(edits);
        edits.trim.start = s(1);
        QVERIFY(history.commit(edits));
        QVERIFY(!history.commit(edits));
        QCOMPARE(history.undo().trim.start, Time(0));
        QCOMPARE(history.redo().trim.start, s(1));
    }
    void untouchedExportCopiesEverything() {
        const auto plan = planExport(source(), initialEdits(source()), {});
        QVERIFY(plan.error.isEmpty());
        QVERIFY(plan.copyVideo);
        QVERIFY(!plan.copyAudio);  // two tracks collapse into one mix by default
        auto edits = initialEdits(source());
        edits.collapse = false;
        const auto separate = planExport(source(), edits, {});
        QVERIFY(separate.copyAudio);
        QCOMPARE(separate.copiedAudio, (QList<int>{0, 1}));
    }
    void misalignedOrAdjustedAudioIsEncoded() {
        auto src = source();
        src.audio[0].start = s(0.3);  // starts 300 ms after the video
        auto edits = initialEdits(src);
        edits.collapse = false;
        edits.gains[1] = 0.5;
        const auto plan = planExport(src, edits, {});
        QVERIFY(plan.error.isEmpty());
        QVERIFY(plan.copiedAudio.isEmpty());
        QVERIFY(plan.summary.contains("encode AAC"));
    }
    void nearlyAlignedAudioIsEncoded() {
        // 50 ms early plus AAC priming would exceed the output check: re-encode it.
        auto src = source();
        src.videoStart = s(.05);
        src.audio[0].start = 0;
        src.audio[1].start = s(.04);
        auto edits = initialEdits(src);
        edits.collapse = false;
        QCOMPARE(planExport(src, edits, {}).copiedAudio, (QList<int>{1}));
    }
    void temporalEditsEncodeUnlessFastCopy() {
        auto edits = initialEdits(source());
        edits.deletes = {{s(3), s(4)}};
        QVERIFY(!planExport(source(), edits, {}).copyVideo);
        ExportOptions fast; fast.fastCopy = true;
        QVERIFY(!planExport(source(), edits, fast).error.isEmpty());  // needs keyframes
        const auto plan = planExport(source(), edits, fast, {0, s(2), s(4), s(6), s(8)});
        QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
        QVERIFY(plan.copyVideo);
        // Snapped to the nearest keyframes: 3 s → 2 s or 4 s, 4 s stays.
        QCOMPARE(plan.ranges.first().start, Time(0));
        QCOMPARE(plan.ranges.last().end, s(10));
    }
    void compressionBudget() {
        ExportOptions options; options.compress = true; options.targetMB = 0.01;
        QVERIFY(!planExport(source(), initialEdits(source()), options).error.isEmpty());
        options.targetMB = 20;
        const auto plan = planExport(source(), initialEdits(source()), options);
        QVERIFY(plan.error.isEmpty());
        QVERIFY(plan.videoKbps > 150);
    }
    void extractTrackPlansAudioOnly() {
        ExportOptions options; options.extractTrack = 1;
        const auto plan = planExport(source(), initialEdits(source()), options);
        QVERIFY(plan.error.isEmpty());
        QCOMPARE(plan.audioOutputs, 1);
        options.extractTrack = 5;
        QVERIFY(!planExport(source(), initialEdits(source()), options).error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(CoreTest)
#include "CoreTest.moc"
