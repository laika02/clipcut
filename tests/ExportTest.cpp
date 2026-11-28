// End-to-end export tests against generated recordings with awkward timing.
//
// Every source frame's brightness encodes its frame number, and every audio track
// beeps for 100 ms at each whole second of the *video* timeline. After an export
// the first frame's brightness says which frame the output starts on, and each
// beep's position says where the audio landed, so missing, extra or shifted
// video or audio is caught independently of the exporter's own verification.
// Needs ffmpeg and ffprobe beside the test or on PATH.
#include <QtTest>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QJsonDocument>
#include <QJsonArray>
#include <cmath>
#include <limits>
#include <cstring>
#include "core/Edit.hpp"
#include "export/Export.hpp"
using namespace clipcut;

namespace {
constexpr int Rate = 30;
Time s(double value) { return fromSeconds(value); }

struct Recording {
    QString name, container;
    double videoOffset = 0;  // seconds the video starts after the audio
    double audioTail = 0;    // seconds the audio runs past the video
    int tracks = 2;
    bool variableRate = false;
};

QByteArray tool(const QString &name, const QStringList &args) { return runTool(mediaTool(name), args, nullptr, 300000); }

// Mean of the Y plane (limited range, as generated).
double luma(const QByteArray &frame) {
    double total = 0;
    for (char c : frame) total += static_cast<unsigned char>(c);
    return frame.isEmpty() ? -1 : total / frame.size();
}

// Brightness 16 + 7·N mod 220 identifies frame N within a 31-frame cycle; the
// tests also compare against the neighbouring frames to catch off-by-one cuts.
double frameLuma(int n) { return 16 + (n * 7) % 220; }

QList<double> onsets(const QByteArray &pcm) {
    // Mono 48 kHz float: report each beep's start, using 2 ms windows.
    QList<double> result;
    const int window = 96;
    const qint64 samples = pcm.size() / qint64(sizeof(float));
    bool loud = false;
    for (qint64 at = 0; at + window <= samples; at += window) {
        double sum = 0;
        for (int i = 0; i < window; ++i) {
            float value;
            std::memcpy(&value, pcm.constData() + (at + i) * sizeof(float), sizeof(float));
            sum += value * value;
        }
        const bool now = std::sqrt(sum / window) > .05;
        if (now && !loud) result.append(double(at) / 48000);
        loud = now;
    }
    return result;
}

double rms(const QByteArray &pcm, double from, double to) {
    const qint64 first = qint64(from * 48000), last = std::min<qint64>(pcm.size() / sizeof(float), qint64(to * 48000));
    double sum = 0;
    for (qint64 i = first; i < last; ++i) {
        float value;
        std::memcpy(&value, pcm.constData() + i * sizeof(float), sizeof(float));
        sum += value * value;
    }
    return last > first ? std::sqrt(sum / (last - first)) : 0;
}
}

class ExportTest : public QObject {
    Q_OBJECT
    QTemporaryDir directory;
    QHash<QString, Source> sources;
    QHash<QString, QVector<Time>> keyframes;
    QStringList lastCommands;  // the latest export's FFmpeg commands, for failure details

    QString make(const Recording &r) {
        const QString path = directory.filePath(r.name + "." + r.container);
        const double length = 10;
        // Video: 320x240, H.264 with B-frames and a 2 s keyframe interval.
        QString video = QString("nullsrc=s=320x240:r=%1:d=%2,geq=lum='16+mod(N*7\\,220)':cb=128:cr=128").arg(Rate).arg(length);
        QStringList args{"-v", "error", "-y", "-f", "lavfi", "-i", video};
        for (int t = 0; t < r.tracks; ++t) {
            // Beeps at whole seconds of the video timeline: shift by the video offset.
            const QString beep = QString("aevalsrc=exprs='0.5*sin(2*PI*%1*t)*lt(mod(t-%2\\,1)\\,0.1)*gte(t\\,%2)':s=48000:d=%3")
                                     .arg(440 + 220 * t).arg(r.videoOffset, 0, 'f', 3).arg(length + r.videoOffset + r.audioTail, 0, 'f', 3);
            args += {"-f", "lavfi", "-i", beep};
        }
        args += {"-map", "0:v"};
        for (int t = 0; t < r.tracks; ++t) args += {"-map", QString("%1:a").arg(t + 1)};
        QStringList filters;
        if (r.variableRate) filters << "setpts='(N/30+if(mod(N\\,7)\\,0\\,0.012))/TB'";
        if (r.videoOffset > 0) filters << QString("setpts=PTS+%1/TB").arg(r.videoOffset, 0, 'f', 3);
        if (!filters.isEmpty()) args += {"-vf", filters.join(',')};
        args += {"-c:v", "libx264", "-preset", "veryfast", "-bf", "2", "-g", "60", "-keyint_min", "60", "-sc_threshold", "0", "-pix_fmt", "yuv420p"};
        if (r.variableRate) args += {"-fps_mode", "passthrough"};
        args += {"-c:a", "aac", "-b:a", "96k", path};
        tool("ffmpeg", args);
        return path;
    }
    void exportFile(const Source &source, const Edits &edits, ExportOptions options, const QString &output, const QVector<Time> &keys = {}) {
        options.overwrite = true;
        const auto plan = planExport(source, edits, options, keys);
        QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
        ExportJob job;
        QSignalSpy finished(&job, &ExportJob::finished);
        QStringList stages;
        lastCommands.clear();
        connect(&job, &ExportJob::logEvent, this, [&](const QString &type, const QJsonObject &data) {
            if (type != "export_stage") return;
            stages << data["arguments"].toArray().last().toString().section('/', -1) + ": " + data["stage"].toString();
            QStringList command;
            for (const auto &argument : data["arguments"].toArray()) command << argument.toString();
            lastCommands << data["stage"].toString() + ": ffmpeg " + command.join(' ');
        });
        job.start(plan, output);
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty(), 600000);
        QVERIFY2(finished.first()[0].toBool(), qPrintable(finished.first()[2].toString() + "\nStages: " + stages.join("; ")));
    }
    // Checks the output against the kept ranges (video time) of `source`.
    void verify(const QString &output, const Source &source, const QList<Interval> &ranges, const QList<int> &tracks, bool exactStart = true) {
        Time total = 0;
        for (auto r : ranges) total += r.end - r.start;
        const auto json = QJsonDocument::fromJson(tool("ffprobe", {"-v", "error", "-show_streams", "-show_format", "-of", "json", output})).object();
        int audioStreams = 0;
        for (auto v : json["streams"].toArray()) audioStreams += v.toObject()["codec_type"].toString() == "audio";
        QCOMPARE(audioStreams, tracks.size());
        // Video: starts on the frame at the first kept time.
        if (exactStart) {
            const auto first = tool("ffmpeg", {"-v", "error", "-i", output, "-map", "0:v:0", "-frames:v", "1", "-vf", "scale=32:32", "-f", "rawvideo", "-pix_fmt", "yuv420p", "pipe:1"}).left(32 * 32);
            const int expected = int(std::llround(seconds(ranges.first().start) * Rate));
            const double value = luma(first);
            QVERIFY2(std::abs(value - frameLuma(expected)) < 2.5,
                     qPrintable(QString("first frame brightness %1, expected frame %2 (%3); neighbours %4 / %5")
                                    .arg(value).arg(expected).arg(frameLuma(expected)).arg(frameLuma(expected - 1)).arg(frameLuma(expected + 1))));
        }
        // Audio: every beep in the kept ranges, at its mapped output time, and nothing else.
        QList<double> expected;
        Time offset = 0;
        for (auto r : ranges) {
            for (int k = int(std::ceil(seconds(r.start))); k < seconds(r.end); ++k) expected << seconds(offset) + k - seconds(r.start);
            // A section that starts inside a beep shows it as an onset at the section start.
            const double into = seconds(r.start) - std::floor(seconds(r.start));
            if (into > 0 && into < .095) expected << seconds(offset);
            offset += r.end - r.start;
        }
        std::sort(expected.begin(), expected.end());
        // Beeps are measured from each track's first sample; express them relative to the first video frame.
        // Earliest timestamp among the stream's first packets (%+#N counts packets of
        // all streams, and B-frames make the first video packet's pts not the earliest).
        const auto first = [&](const QString &stream) {
            const auto text = tool("ffprobe", {"-v", "error", "-select_streams", stream, "-read_intervals", "%+#400", "-show_entries", "packet=pts_time", "-of", "csv=p=0", output});
            double earliest = std::numeric_limits<double>::max();
            for (const auto &line : text.split('\n')) {
                bool ok = false;  // skip N/A timestamps and side-data lines
                const double value = line.trimmed().toDouble(&ok);
                if (ok) earliest = std::min(earliest, value);
            }
            return earliest;
        };
        const double videoStart = first("v:0");
        for (int i = 0; i < tracks.size(); ++i) {
            const double lead = first(QString("a:%1").arg(i)) - videoStart;
            const auto pcm = tool("ffmpeg", {"-v", "error", "-i", output, "-map", QString("0:a:%1").arg(i), "-ac", "1", "-ar", "48000", "-f", "f32le", "pipe:1"});
            const double length = double(pcm.size()) / sizeof(float) / 48000;
            QVERIFY2(std::abs(length - seconds(total)) < .06, qPrintable(QString("audio %1 lasts %2 s, video timeline %3 s").arg(i).arg(length).arg(seconds(total))));
            if (tracks[i] < 0) continue;  // muted / mixed tracks are checked by the caller
            auto found = onsets(pcm);
            for (auto &t : found) t += lead;
            QString detail = QString("track %1 (first video packet %2 s, audio lead %3 s): expected beeps at").arg(i).arg(videoStart, 0, 'f', 3).arg(lead, 0, 'f', 3);
            for (auto t : expected) detail += QString(" %1").arg(t, 0, 'f', 3);
            detail += ", found";
            for (auto t : found) detail += QString(" %1").arg(t, 0, 'f', 3);
            detail += "\n  first audio packet lines: " + QString::fromUtf8(tool("ffprobe", {"-v", "error", "-select_streams", QString("a:%1").arg(i), "-read_intervals", "%+#6", "-show_entries", "packet=pts_time", "-of", "csv=p=0", output})).simplified();
            detail += "\n  output streams:\n" + QString::fromUtf8(tool("ffprobe", {"-v", "error", "-show_entries", "stream=index,codec_name,start_time,duration:stream_tags=:format=start_time", "-of", "compact", output})).trimmed();
            detail += "\n  export commands:\n    " + lastCommands.join("\n    ");
            QVERIFY2(found.size() == expected.size(), qPrintable(detail));
            for (int k = 0; k < found.size(); ++k) QVERIFY2(std::abs(found[k] - expected[k]) < .025, qPrintable(detail));
        }
        // The exporter's own end check, repeated independently.
        tool("ffmpeg", {"-v", "error", "-xerror", "-i", output, "-map", "0", "-f", "null", "-"});
    }
    QVector<Time> keys(const Source &source) {
        const auto text = tool("ffprobe", {"-v", "error", "-select_streams", "v:0", "-show_packets", "-show_entries", "packet=pts_time,flags", "-of", "csv=p=0", source.path});
        QVector<Time> result;
        for (const auto &line : text.split('\n')) {
            const auto cells = line.split(',');
            if (cells.value(1).contains('K')) result << fromSeconds(cells.value(0).toDouble()) - source.videoStart;
        }
        std::sort(result.begin(), result.end());
        return result;
    }

private slots:
    void initTestCase() {
        QVERIFY(directory.isValid());
        if (mediaTool("ffmpeg").isEmpty() || mediaTool("ffprobe").isEmpty()) QSKIP("ffmpeg and ffprobe are required");
        const QList<Recording> recordings{
            {"aligned", "mkv"},
            {"offset", "mkv", .1, .3},
            {"offset", "mp4", .1, .3},
            {"variable", "mkv", 0, 0, 2, true},
            {"fourtracks", "mkv", .05, .2, 4},
        };
        for (const auto &r : recordings) {
            const auto path = make(r);
            const auto source = probeSource(path);
            QVERIFY2(std::abs(seconds(source.duration) - 10) < .05, qPrintable(QString("%1 timeline %2 s").arg(path).arg(seconds(source.duration))));
            sources[r.name + "." + r.container] = source;
        }
    }
    void exports_data() {
        QTest::addColumn<QString>("recording");
        QTest::addColumn<QString>("kind");
        for (const auto &name : {"aligned.mkv", "offset.mkv", "offset.mp4", "variable.mkv", "fourtracks.mkv"})
            for (const auto &kind : {"untouched", "trim", "cuts", "fastcopy", "crop"})
                QTest::newRow(qPrintable(QString("%1 %2").arg(name, kind))) << QString(name) << QString(kind);
    }
    void exports() {
        QFETCH(QString, recording);
        QFETCH(QString, kind);
        const auto source = sources.value(recording);
        auto edits = initialEdits(source);
        edits.collapse = false;
        ExportOptions options;
        QVector<Time> keyList;
        if (kind == "trim") edits.trim = {s(1.25), s(8)};
        if (kind == "cuts") { edits.trim = {s(.5), source.duration}; edits.deletes = {{s(2.5), s(3.2)}, {s(5), s(6.5)}, {s(8.85), s(9.15)}}; }
        if (kind == "crop") edits.crop = QRect(40, 20, 200, 160);
        if (kind == "fastcopy") {
            keyList = keys(source);
            QVERIFY(keyList.size() >= 4);
            options.fastCopy = true;
            edits.trim = {keyList[1], source.duration};
            edits.deletes = {{keyList[2], keyList[3]}};
        }
        const auto output = directory.filePath(QString("%1-%2.%3").arg(recording.section('.', 0, 0), kind, kind == "fastcopy" ? "mkv" : "mp4"));
        exportFile(source, edits, options, output, keyList);
        if (QTest::currentTestFailed()) return;
        const auto plan = planExport(source, edits, options, keyList);
        QList<int> tracks;
        for (int i = 0; i < source.audio.size(); ++i) tracks << i;
        // Variable frame rate: the first frame after a cut is the first at or after it,
        // which the brightness check cannot predict from the nominal rate.
        verify(output, source, plan.ranges, tracks, !recording.startsWith("variable"));
    }
    void mutesGainAndMix() {
        const auto source = sources.value("offset.mkv");
        auto edits = initialEdits(source);
        edits.collapse = false;
        edits.deletes = {{s(4), s(5)}};
        edits.mutes[0] = {{s(1.9), s(3.5)}};  // silences the beeps at 2 s and 3 s
        edits.gains[1] = .5;
        const auto output = directory.filePath("mutes.mkv");
        exportFile(source, edits, {}, output);
        if (QTest::currentTestFailed()) return;
        const auto track0 = tool("ffmpeg", {"-v", "error", "-i", output, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "f32le", "pipe:1"});
        const auto track1 = tool("ffmpeg", {"-v", "error", "-i", output, "-map", "0:a:1", "-ac", "1", "-ar", "48000", "-f", "f32le", "pipe:1"});
        QVERIFY(rms(track0, 2, 2.1) < .005);
        QVERIFY(rms(track0, 3, 3.1) < .005);
        QVERIFY(rms(track0, 1, 1.1) > .2);
        // Track 1 at half volume: compare its beep with the same beep in the source level (≈0.35 rms).
        const double level = rms(track1, 1.02, 1.08);
        QVERIFY2(level > .14 && level < .21, qPrintable(QString("track 1 beep rms %1, expected ≈0.177").arg(level)));
        verify(output, source, kept(edits), {-1, 1});
        // Collapsed mix: one track, both beeps present.
        edits.collapse = true;
        edits.mutes.clear();
        edits.gains.clear();
        const auto mixed = directory.filePath("mix.mp4");
        exportFile(source, edits, {}, mixed);
        if (QTest::currentTestFailed()) return;
        verify(mixed, source, kept(edits), {0});
        // Untouched video with the default mix: video copied, audio mixed and shifted.
        const auto untouched = initialEdits(source);
        QVERIFY(untouched.collapse);
        const auto copied = directory.filePath("untouched-mix.mkv");
        exportFile(source, untouched, {}, copied);
        if (QTest::currentTestFailed()) return;
        verify(copied, source, kept(untouched), {0});
    }
    void extractAndCompress() {
        const auto source = sources.value("offset.mp4");
        auto edits = initialEdits(source);
        edits.deletes = {{s(3), s(4.5)}};
        ExportOptions extract; extract.extractTrack = 1;
        const auto audio = directory.filePath("track2.m4a");
        exportFile(source, edits, extract, audio);
        if (QTest::currentTestFailed()) return;
        const auto pcm = tool("ffmpeg", {"-v", "error", "-i", audio, "-ac", "1", "-ar", "48000", "-f", "f32le", "pipe:1"});
        QVERIFY(std::abs(double(pcm.size()) / sizeof(float) / 48000 - 8.5) < .06);
        QCOMPARE(onsets(pcm).size(), 8);  // beeps at 0,1,2 | 5..9 → 3 + 5

        ExportOptions compress; compress.compress = true; compress.targetMB = .6; compress.scale = .5;
        const auto small = directory.filePath("compressed.mp4");
        exportFile(source, edits, compress, small);
        if (QTest::currentTestFailed()) return;
        QVERIFY(QFileInfo(small).size() <= 600000);
        const auto json = QJsonDocument::fromJson(tool("ffprobe", {"-v", "error", "-select_streams", "v:0", "-show_streams", "-of", "json", small})).object();
        QCOMPARE(json["streams"].toArray().first().toObject()["width"].toInt(), 160);
    }
};

QTEST_GUILESS_MAIN(ExportTest)
#include "ExportTest.moc"
