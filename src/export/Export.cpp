#include "Export.hpp"
#include <QtConcurrent>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QProcess>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QDir>
#include <QTemporaryDir>
#include <QSaveFile>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <sys/stat.h>
#endif
#include <stdexcept>
#include <algorithm>

namespace clipcut {
static QString timeArg(Time value) { return QString::number(seconds(value), 'f', 9); }
// Stream copy cannot trim at an exact time: FFmpeg's demuxer seek may land on an
// earlier keyframe (a whole GOP early in Matroska) and copy keeps every packet from
// there. Fast-copy boundaries are IDR keyframes, so seek coarsely, keep source
// timestamps (-copyts) and drop packets whose presentation time lies outside the range.
static QStringList copySeek(const ExportPlan &p, Interval r) {
    const Time coarse = r.start + p.source.videoStart - p.source.formatStart - 5 * Second;
    return coarse > 0 ? QStringList{"-ss", timeArg(coarse)} : QStringList{};
}
static QString copyDrop(const ExportPlan &p, Interval r, bool withEnd) {
    const Time half = p.source.fps() > 0 ? fromSeconds(.5 / p.source.fps()) : Second / 120;
    QString expression = QString("lt(pts*tb\\,%1)").arg(timeArg(p.source.videoStart + r.start - half));
    if (withEnd && r.end < p.source.duration) expression += QString("+gte(pts*tb\\,%1)").arg(timeArg(p.source.videoStart + r.end - half));
    return expression;
}
static void fail(const QString &message) { throw std::runtime_error(message.toStdString()); }
static bool sameFile(const QString &a,const QString &b) {
#ifdef Q_OS_WIN
    auto open=[](const QString &path){return CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);};
    auto first=open(a),second=open(b);BY_HANDLE_FILE_INFORMATION x{},y{};
    bool same=first!=INVALID_HANDLE_VALUE&&second!=INVALID_HANDLE_VALUE&&GetFileInformationByHandle(first,&x)&&GetFileInformationByHandle(second,&y)&&x.dwVolumeSerialNumber==y.dwVolumeSerialNumber&&x.nFileIndexHigh==y.nFileIndexHigh&&x.nFileIndexLow==y.nFileIndexLow;
    if(first!=INVALID_HANDLE_VALUE)CloseHandle(first);if(second!=INVALID_HANDLE_VALUE)CloseHandle(second);return same;
#else
    struct stat x{},y{};return stat(QFile::encodeName(a).constData(),&x)==0&&stat(QFile::encodeName(b).constData(),&y)==0&&x.st_dev==y.st_dev&&x.st_ino==y.st_ino;
#endif
}
QString mediaTool(const QString &name) {
    QString local = QCoreApplication::applicationDirPath() + '/' + name;
#ifdef Q_OS_WIN
    local += ".exe";
#endif
    if (QFileInfo::exists(local)) return local;
    return QStandardPaths::findExecutable(name);
}
QByteArray runTool(const QString &program, const QStringList &args, std::atomic_bool *cancel, int timeoutMs) {
    if (program.isEmpty()) fail("FFmpeg/ffprobe is missing. Use the complete portable package or install the tools.");
    QProcess process; process.start(program, args);
    if (!process.waitForStarted(5000)) fail(process.errorString());
    QElapsedTimer timer; timer.start(); QByteArray output, errors;
    while (process.state() != QProcess::NotRunning) {
        process.waitForReadyRead(50); output += process.readAllStandardOutput(); errors += process.readAllStandardError();
        if ((cancel && *cancel) || timer.elapsed() > timeoutMs) {
            process.kill(); process.waitForFinished(3000); fail(cancel && *cancel ? "Cancelled" : "Media analysis timed out");
        }
    }
    output += process.readAllStandardOutput(); errors += process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) fail(QString::fromUtf8(errors).right(4000));
    return output;
}
// Presentation extent of each stream, from packet timestamps at the head and
// tail of the file. Container durations are not used: Matroska reports the
// longest stream, and audio usually outlasts the last video frame.
struct Extent { double start = 0, end = 0; bool valid = false; };
static QHash<int, Extent> packetExtents(const QString &path, std::atomic_bool *cancel) {
    const auto format = QJsonDocument::fromJson(runTool(mediaTool("ffprobe"),
        {"-v", "error", "-show_entries", "format=start_time,duration", "-of", "json", path}, cancel)).object()["format"].toObject();
    const double start = format["start_time"].toString().toDouble(), duration = format["duration"].toString().toDouble();
    const auto tail = QString::number(std::max(start, start + duration - 30), 'f', 6);
    const auto json = QJsonDocument::fromJson(runTool(mediaTool("ffprobe"),
        // An open-ended second interval reads nothing in ffprobe; give it an explicit end.
        {"-v", "error", "-read_intervals", "%+#200," + tail + "%+1000000", "-show_entries", "packet=stream_index,pts_time,duration_time",
         "-of", "json", path}, cancel, 180000)).object();
    QHash<int, QVector<std::pair<double, double>>> packets;
    for (const auto &value : json["packets"].toArray()) {
        const auto packet = value.toObject();
        bool ok = false; const double pts = packet["pts_time"].toString().toDouble(&ok);
        if (ok) packets[packet["stream_index"].toInt()].append({pts, packet["duration_time"].toString().toDouble()});
    }
    QHash<int, Extent> result;
    for (auto it = packets.begin(); it != packets.end(); ++it) {
        auto &list = it.value(); std::sort(list.begin(), list.end());
        Extent extent; extent.start = list.first().first; extent.valid = true;
        // A missing packet duration falls back to the stream's last packet spacing.
        const double spacing = list.size() > 1 ? list.last().first - list[list.size() - 2].first : 0;
        for (const auto &[pts, length] : list) extent.end = std::max(extent.end, pts + (length > 0 ? length : spacing));
        result[it.key()] = extent;
    }
    return result;
}
Source probeSource(const QString &path) {
    auto json = QJsonDocument::fromJson(runTool(mediaTool("ffprobe"), {"-v", "error", "-show_format", "-show_streams", "-of", "json", path})).object();
    auto source = sourceFromProbe(path, json);
    // Matroska stream IDs use TrackNumber, not ffprobe's ordinal or pad arrival order.
    QFile file(path);
    if(file.open(QIODevice::ReadOnly)) {
        auto data=file.read(8*1024*1024);
        auto integer=[&](int &pos,int maximum,bool keepMarker)->quint64 {
            if(pos>=data.size())return 0;
            unsigned char first=data[pos];int length=1;unsigned char marker=0x80;while(length<=maximum&&!(first&marker)){marker>>=1;++length;}
            if(length>maximum||pos+length>data.size()){pos=data.size();return 0;}
            quint64 value=keepMarker?first:first&~marker;++pos;for(int i=1;i<length;++i)value=(value<<8)|static_cast<unsigned char>(data[pos++]);return value;
        };
        auto header=[&](int &pos,quint64 &id,int &end)->bool {
            if(pos>=data.size())return false;id=integer(pos,4,true);quint64 size=integer(pos,8,false);
            end=int(std::min<quint64>(data.size(),quint64(pos)+size));return id!=0;
        };
        int pos=0,end=0;quint64 id=0;
        if(header(pos,id,end)&&id==0x1a45dfa3){
            pos=end;
            if(header(pos,id,end)&&id==0x18538067){
                while(pos<data.size()){
                    int next=0;if(!header(pos,id,next))break;
                    if(id==0x1654ae6b){
                        int ordinal=0;
                        while(pos<next){int entryEnd=0;if(!header(pos,id,entryEnd))break;
                            if(id==0xae){quint64 number=0,type=0;while(pos<entryEnd){int fieldEnd=0;if(!header(pos,id,fieldEnd))break;quint64 value=0;for(int j=pos;j<fieldEnd&&j<pos+8;++j)value=(value<<8)|static_cast<unsigned char>(data[j]);if(id==0xd7)number=value;else if(id==0x83)type=value;pos=fieldEnd;}
                                if(type==2&&ordinal<source.audio.size())source.audio[ordinal++].containerId=int(number);
                            }pos=entryEnd;
                        }break;
                    }
                    if(next<=pos)break;pos=next;
                }
            }
        }
    }
    if (source.videoIndex >= 0) {
        // The timeline ends with the last video frame, not with the longest stream.
        const auto video = packetExtents(path, nullptr).value(source.videoIndex);
        if (video.valid && video.end > seconds(source.videoStart)) source.duration = fromSeconds(video.end) - source.videoStart;
    }
    if (source.videoIndex < 0 || source.duration <= 0 || source.width <= 0) fail("The file does not contain a readable video stream with a known duration.");
    return source;
}
// Sections are read through as few inputs as possible: one decoder feeds every
// section in a cluster (split/trim drop frames until each section begins, so
// nothing is buffered), and clusters separated by long deleted stretches get
// their own seeking input instead of decoding the gap.
struct Cluster { Time start = 0, end = 0; QList<int> ranges; };
static QList<Cluster> clusterRanges(const QList<Interval> &ranges) {
    QList<Cluster> result;
    for (int i = 0; i < ranges.size(); ++i) {
        if (result.isEmpty() || ranges[i].start - result.last().end > 30 * Second) result.append(Cluster{ranges[i].start, ranges[i].end, {}});
        result.last().end = ranges[i].end;
        result.last().ranges.append(i);
    }
    // Each input holds its own decoder buffers; bound them by merging the closest clusters.
    while (result.size() > 6) {
        int best = 0;
        for (int i = 1; i + 1 < result.size(); ++i)
            if (result[i + 1].start - result[i].end < result[best + 1].start - result[best].end) best = i;
        result[best].end = result[best + 1].end;
        result[best].ranges += result[best + 1].ranges;
        result.removeAt(best + 1);
    }
    return result;
}
// Input i covers cluster i; its time zero is the video's time `cluster.start`.
// Each input starts up to 0.5 s before its cluster: an AAC decoder needs the frame
// before a seek point to reconstruct audio, so decoding from exactly the cluster start
// leaves its first ~25 ms partly silent (FFmpeg 9.0 adds no pre-roll of its own).
// Trims are offset by the pre-roll, so it never reaches the output.
static Time preroll(const ExportPlan &p, const Cluster &c) {
    return std::clamp<Time>(c.start + p.source.videoStart - p.source.formatStart, 0, Second / 2);
}
static QStringList clusterInputs(const ExportPlan &p, const QList<Cluster> &clusters) {
    QStringList args;
    for (const auto &c : clusters) {
        const Time lead = preroll(p, c);
        const Time at = c.start + p.source.videoStart - p.source.formatStart - lead;
        if (at > 0) args += {"-ss", timeArg(at)};
        args += {"-t", timeArg(c.end - c.start + lead + Second / 2), "-i", p.source.path};
    }
    return args;
}
struct Graph { QStringList filters, outputs; };
static QString labels(const QString &prefix, int count) {
    QString text;
    for (int i = 0; i < count; ++i) text += QString("[%1%2]").arg(prefix).arg(i);
    return text;
}
static Graph videoGraph(const ExportPlan &p, const QList<Cluster> &clusters) {
    Graph g;
    QString joined;
    for (int c = 0; c < clusters.size(); ++c) {
        const auto &cluster = clusters[c];
        const QString branch = QString("vs%1_").arg(c);
        const int count = cluster.ranges.size();
        g.filters << QString("[%1:%2]%3").arg(c).arg(p.source.videoIndex).arg(count > 1 ? QString("split=%1").arg(count) + labels(branch, count) : "null[" + branch + "0]");
        for (int k = 0; k < count; ++k) {
            const auto r = p.ranges[cluster.ranges[k]];
            g.filters << QString("[%1%2]trim=start=%3:end=%4,setpts=PTS-STARTPTS[v%5]").arg(branch).arg(k).arg(timeArg(r.start - cluster.start + preroll(p, cluster)), timeArg(r.end - cluster.start + preroll(p, cluster))).arg(cluster.ranges[k]);
            joined += QString("[v%1]").arg(cluster.ranges[k]);
        }
    }
    QStringList post;
    if (p.edits.crop != QRect(0, 0, p.source.width, p.source.height)) {
        const auto c = p.edits.crop;
        post << QString("crop=%1:%2:%3:%4").arg(c.width()).arg(c.height()).arg(c.x()).arg(c.y());
    }
    if (p.options.compress && p.options.scale != 1) post << QString("scale=trunc(iw*%1/2)*2:trunc(ih*%1/2)*2:flags=lanczos").arg(p.options.scale);
    if (p.options.compress && p.options.reduceFps && p.source.fps() > 30.001) post << "fps=30";
    post << ((!p.options.compress && p.options.profile == "vaapi") ? "format=nv12,hwupload" : "format=yuv420p");
    const QString join = p.ranges.size() > 1 ? QString("concat=n=%1:v=1:a=0,").arg(p.ranges.size()) : QString("null,");
    g.filters << joined + join + post.join(',') + "[vout]";
    g.outputs << "[vout]";
    return g;
}
// One output per encoded track (or one mix). Section k of every track is cut to
// lengths[k], the duration of the video actually written for that section.
static Graph audioGraph(const ExportPlan &p, const QList<Cluster> &clusters, const QList<Time> &lengths, const QList<int> &tracks) {
    Graph g;
    if (tracks.isEmpty()) return g;
    QStringList joined;
    for (int j = 0; j < tracks.size(); ++j) {
        const int track = tracks[j];
        QString parts;
        for (int c = 0; c < clusters.size(); ++c) {
            const auto &cluster = clusters[c];
            const int count = cluster.ranges.size();
            const QString branch = QString("as%1_%2_").arg(j).arg(c);
            // async/first_pts pad a late-starting track with silence from the section start.
            g.filters << QString("[%1:%2]aresample=48000:async=1:first_pts=0,aformat=sample_fmts=flt:channel_layouts=stereo,%3")
                             .arg(c).arg(p.source.audio[track].streamIndex).arg(count > 1 ? QString("asplit=%1").arg(count) + labels(branch, count) : "anull[" + branch + "0]");
            for (int k = 0; k < count; ++k) {
                const int index = cluster.ranges[k];
                const auto r = p.ranges[index];
                const Time length = lengths[index];
                QStringList conditions;
                for (auto m : muted(p.edits, track, {r.start, r.start + length}))
                    conditions << QString("gte(t,%1)*lt(t,%2)").arg(timeArg(m.start - r.start), timeArg(m.end - r.start));
                const Time from = r.start - cluster.start + preroll(p, cluster);
                QString chain = QString("atrim=start=%1:end=%2,asetpts=PTS-STARTPTS").arg(timeArg(from), timeArg(from + length));
                if (!conditions.isEmpty()) chain += ",aeval=exprs='if(" + conditions.join('+') + ",0,val(ch))':c=same";
                if (gain(p.edits, track) != 1.0) chain += QString(",volume=%1").arg(gain(p.edits, track), 0, 'f', 6);
                chain += QString(",apad=whole_dur=%1,atrim=duration=%1").arg(timeArg(length));
                g.filters << QString("[%1%2]%3[a%4_%5]").arg(branch).arg(k).arg(chain).arg(j).arg(index);
            }
        }
        for (int i = 0; i < p.ranges.size(); ++i) parts += QString("[a%1_%2]").arg(j).arg(i);
        const QString out = QString("[t%1]").arg(j);
        g.filters << parts + (p.ranges.size() > 1 ? QString("concat=n=%1:v=0:a=1").arg(p.ranges.size()) : QString("anull")) + out;
        joined << out;
    }
    if (p.edits.collapse && p.edits.included.size() > 1 && tracks.size() > 1) {
        // Fixed headroom (1/N), matching the preview mix.
        g.filters << joined.join("") + QString("amix=inputs=%1:normalize=0:duration=longest,volume=%2[mix]").arg(tracks.size()).arg(1.0 / tracks.size(), 0, 'f', 9);
        g.outputs << "[mix]";
    } else g.outputs = joined;
    return g;
}
ExportPlan planExport(const Source &s, const Edits &e, const ExportOptions &o, const QVector<Time> &keys) {
    ExportPlan p; p.source = s; p.edits = e; p.options = o;
    if (o.extractTrack >= 0) {
        if (o.extractTrack >= s.audio.size()) { p.error = "That audio track is unavailable."; return p; }
        p.edits.included = {o.extractTrack}; p.edits.collapse = false;
        if (o.original) { p.edits.trim = {0, s.duration}; p.edits.deletes.clear();p.edits.mutes.clear(); }
    }
    p.ranges = kept(p.edits);
    if (p.ranges.isEmpty()) { p.error = "No video remains. Adjust the trim or delete ranges."; return p; }
    bool temporal = temporalEdits(s, p.edits);
    bool cropped = e.crop != QRect(0, 0, s.width, s.height);
    p.copyVideo = o.extractTrack < 0 && !cropped && !o.compress && !o.forceEncode && !temporal;
    if (o.fastCopy && temporal && !cropped && !o.compress && !o.forceEncode && o.extractTrack < 0) {
        if (keys.isEmpty()) { p.error = "Keyframe analysis is still running. Try again when it finishes."; return p; }
        if (s.videoCodec != "h264") { p.error = "Fast copy cuts are validated for H.264 only. Choose Frame accurate for this codec."; return p; }
        auto snap = [&](Time value) {
            if (value <= 0) return Time(0);
            if (value >= s.duration) return s.duration;
            auto it = std::lower_bound(keys.begin(), keys.end(), value);
            if (it == keys.end()) return s.duration;
            if (it == keys.begin()) return *it;
            return value - *(it - 1) < *it - value ? *(it - 1) : *it;
        };
        for (auto &r : p.ranges) { r.start = snap(r.start); r.end = snap(r.end); }
        p.ranges = normalize(p.ranges); p.copyVideo = true;
        if (p.ranges.isEmpty()) { p.error = "Snapping leaves no retained content. Use Frame accurate."; return p; }
    }
    for (auto r : p.ranges) p.duration += r.end - r.start;
    p.audioOutputs = p.edits.included.isEmpty() ? 0 : p.edits.collapse ? 1 : p.edits.included.size();
    for(auto track:p.edits.included) {
        bool hasMute=false;for(auto r:p.ranges)if(!muted(p.edits,track,r).isEmpty()){hasMute=true;break;}
        // A copied track keeps its own start; copy it only when it starts with the video,
        // otherwise the output would open on audio alone. The output check allows 50 ms
        // between stream starts and a copied AAC track adds its ~21 ms priming, so only
        // tracks within 25 ms are copied; anything further is re-encoded onto the video.
        const bool aligned=std::abs(seconds(s.audio[track].start-s.videoStart))<=.025;
        const bool unity=gain(p.edits,track)==1.0;
        if(!temporal&&!o.compress&&!(p.edits.collapse&&p.edits.included.size()>1)&&!hasMute&&aligned&&unity)p.copiedAudio.append(track);
    }
    p.copyAudio=p.copiedAudio.size()==p.edits.included.size();
    if (o.compress) {
        p.videoKbps = int(o.targetMB * 8000 * 0.97 / seconds(p.duration)) - p.audioOutputs * 128;
        if (p.videoKbps < 150) { p.error = "Target size is too small for the kept duration and audio budget. Increase MB or shorten the clip."; return p; }
    }
    p.summary = o.extractTrack >= 0 ? (p.copyAudio ? "Audio: original codec, copied" : "Audio: edited, encode AAC") :
        QString("Video: %1 · Audio: %2").arg(p.copyVideo ? "copy" : o.compress ? "two-pass H.264" : "encode H.264", p.audioOutputs == 0 ? "none" : p.copyAudio ? "copy" : !p.copiedAudio.isEmpty()?"copy + encode AAC":p.edits.collapse && p.edits.included.size() > 1 ? "mix to AAC" : "encode AAC");
    return p;
}
ExportJob::ExportJob(QObject *parent) : QObject(parent) {}
ExportJob::~ExportJob() { cancel();m_thread.quit();m_thread.wait(); }
void ExportJob::cancel() { m_cancel = true; }
void ExportJob::start(const ExportPlan &plan, const QString &output) {
    if (m_running) return;
    m_cancel = false; m_running = true; m_progress = 0; m_status = "Preparing export"; emit changed();
    if(m_thread.isRunning()){m_thread.quit();m_thread.wait();}
    m_task=new QObject;m_task->moveToThread(&m_thread);
    connect(&m_thread,&QThread::finished,m_task,&QObject::deleteLater);
    m_thread.start();
    QMetaObject::invokeMethod(m_task,[this, plan, output] {
        QString message; bool success = false;
        try { message = execute(plan, output); success = true; }
        catch (const std::exception &error) { message = QString::fromUtf8(error.what()); }
        QMetaObject::invokeMethod(this, [this, success, output, message] {
            m_running = false; m_status = message; if (success) m_progress = 1; emit changed(); emit finished(success, output, message);
        });
        m_thread.quit();
    },Qt::QueuedConnection);
}
void ExportJob::ffmpeg(const QStringList &args, double base, double weight, Time length, const QString &stage) {
    if (m_cancel) fail("Cancelled");
    QMetaObject::invokeMethod(this, [this, stage] { m_status = stage; emit changed(); });
    // Leave CPU and thread capacity for the preview and progressive analysis.
    QStringList options{"-hide_banner", "-loglevel", qEnvironmentVariableIsSet("CLIPCUT_FFMPEG_DEBUG")?"debug":"error", "-y", "-nostdin", "-progress", "pipe:1", "-nostats", "-filter_threads", "2", "-filter_complex_threads", "2", "-threads", "4"}; options += args;
    if(!args.isEmpty()){options.insert(options.size()-1,"-threads");options.insert(options.size()-1,"4");}
    QProcess process; process.start(mediaTool("ffmpeg"), options);
    if (!process.waitForStarted(5000)) fail(process.errorString());
    QByteArray pending, errors; QElapsedTimer clock; clock.start();
    emit logEvent("export_stage", {{"stage", stage}, {"arguments", QJsonArray::fromStringList(options)}});
    while (process.state() != QProcess::NotRunning) {
        process.waitForReadyRead(50); pending += process.readAllStandardOutput(); errors += process.readAllStandardError(); errors = errors.right(64000);
        while (pending.contains('\n')) {
            int end = pending.indexOf('\n'); auto line = pending.left(end); pending.remove(0, end + 1);
            if (line.startsWith("out_time_us=")) {
                double value = std::clamp(base + weight * line.mid(12).toDouble() * 1000 / std::max(Time(1), length), base, base + weight);
                QMetaObject::invokeMethod(this, [this, value] { m_progress = value; emit changed(); });
            }
        }
        if (m_cancel) { process.kill(); process.waitForFinished(3000); fail("Cancelled"); }
    }
    errors += process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) fail(stage + ": " + QString::fromUtf8(errors).right(4000));
    emit logEvent("export_stage_complete", {{"stage", stage}, {"elapsed_ms", clock.elapsed()}});
}
QString ExportJob::execute(const ExportPlan &p, const QString &output,int attempt) {
    if (!p.error.isEmpty()) fail(p.error);
    if (output.isEmpty()) fail("Choose an output file.");
    if (sameFile(p.source.path,output) || QFileInfo(output).canonicalFilePath() == QFileInfo(p.source.path).canonicalFilePath()) fail("Output must differ from the source.");
    if (QFileInfo::exists(output) && !p.options.overwrite) fail("Output exists. Enable overwrite in the export sheet to replace it.");
    if(p.copyVideo && temporalEdits(p.source,p.edits)) {
        for(auto r:p.ranges){
            QStringList args{"-v","error"};args += copySeek(p,r);
            args += {"-i",p.source.path,"-map",QString("0:%1").arg(p.source.videoIndex),"-frames:v","1","-c:v","copy","-copyts",
                     "-bsf:v","noise=drop="+copyDrop(p,r,false)+",h264_mp4toannexb","-f","h264","pipe:1"};
            auto packet=runTool(mediaTool("ffmpeg"),args,&m_cancel);bool idr=false;
            for(int i=0;i+4<packet.size();++i){
                int offset=0;if(packet[i]==0&&packet[i+1]==0&&packet[i+2]==1)offset=3;else if(packet[i]==0&&packet[i+1]==0&&packet[i+2]==0&&packet[i+3]==1)offset=4;
                if(offset){int type=static_cast<unsigned char>(packet[i+offset])&31;if(type>=1&&type<=5){idr=type==5;break;}}
            }
            if(!idr)fail("A snapped boundary is not an independently decodable H.264 IDR. Choose Frame accurate for this recording.");
        }
    }
    QTemporaryDir temp(QFileInfo(output).absolutePath() + "/.clipcut-XXXXXX");
    if (!temp.isValid()) fail("Could not create temporary files beside the output.");
    QString staged = temp.filePath("result." + QFileInfo(output).suffix());
    if (p.options.original && p.options.extractTrack >= 0) {
        ffmpeg({"-i", p.source.path, "-map", QString("0:%1").arg(p.source.audio[p.options.extractTrack].streamIndex), "-c:a", "copy", "-vn", staged}, 0, .95, p.duration, "Extract original audio");
    } else {
        QList<int> encodedAudio;
        for (auto track : p.edits.included) if (!p.copiedAudio.contains(track)) encodedAudio.append(track);
        const bool extract = p.options.extractTrack >= 0;
        const QString suffix = QFileInfo(output).suffix().toLower();
        const QStringList faststart = suffix == "mp4" || suffix == "m4a" ? QStringList{"-movflags", "+faststart"} : QStringList{};

        if (extract || !p.copyVideo) {
            // Frame accurate: one FFmpeg process decodes, cuts, joins and encodes.
            QList<Time> lengths;
            for (auto r : p.ranges) lengths.append(r.end - r.start);
            const auto inputs = clusterRanges(p.ranges);
            QStringList head;
            if (!extract && !p.options.compress && p.options.profile == "vaapi") head += {"-vaapi_device", "/dev/dri/renderD128"};
            head += clusterInputs(p, inputs);
            int nextInput = inputs.size();
            // Audio copied unchanged (crop-only edits) comes from one more input, started
            // at the video's first frame so it lines up with the encoded video at zero.
            int copiedInput = -1;
            if (!p.copiedAudio.isEmpty()) {
                copiedInput = nextInput++;
                const Time offset = p.source.videoStart - p.source.formatStart;
                if (offset > 0) head += {"-ss", timeArg(offset)};
                head += {"-i", p.source.path};
            }
            const auto video = extract ? Graph{} : videoGraph(p, inputs);
            const auto audio = audioGraph(p, inputs, lengths, encodedAudio);
            QStringList videoCodec;
            if (!extract) {
                if (!p.options.compress && p.options.profile == "nvenc") videoCodec += {"-c:v", "h264_nvenc", "-preset", "p4", "-cq", "20", "-b:v", "0"};
                else if (!p.options.compress && p.options.profile == "qsv") videoCodec += {"-c:v", "h264_qsv", "-global_quality", "20"};
                else if (!p.options.compress && p.options.profile == "vaapi") videoCodec += {"-c:v", "h264_vaapi", "-qp", "20"};
                else videoCodec += {"-c:v", "libx264", "-preset", p.options.compress ? "slow" : p.options.profile == "cpu-balanced" ? "medium" : "fast"};
                if (p.options.compress) videoCodec += {"-b:v", QString::number(p.videoKbps) + "k"};
                else if (p.options.profile.startsWith("cpu")) videoCodec += {"-crf", "20"};
            }
            double base = 0;
            if (p.options.compress) {
                const QString passlog = temp.filePath("pass");
                QStringList pass1 = head;
                pass1 += {"-filter_complex", video.filters.join(';'), "-map", video.outputs.first(), "-an"};
                pass1 += videoCodec;
                pass1 += {"-pass", "1", "-passlogfile", passlog, "-f", "null",
#ifdef Q_OS_WIN
                          "NUL"
#else
                          "/dev/null"
#endif
                };
                ffmpeg(pass1, 0, .4, p.duration, "Compression pass 1");
                videoCodec += {"-pass", "2", "-passlogfile", passlog};
                base = .4;
            }
            QStringList args = head;
            QStringList filters = video.filters + audio.filters;
            if (!filters.isEmpty()) args += {"-filter_complex", filters.join(';')};
            if (!extract) { args += {"-map", video.outputs.first()}; args += videoCodec; }
            int outputIndex = 0;
            for (int j = 0; j < p.edits.included.size() && (!extract || outputIndex == 0); ++j) {
                const int track = p.edits.included[j];
                if (p.copiedAudio.contains(track)) {
                    args += {"-map", QString("%1:%2").arg(copiedInput).arg(p.source.audio[track].streamIndex), QString("-c:a:%1").arg(outputIndex++), "copy"};
                } else if (p.edits.collapse && p.edits.included.size() > 1) {
                    if (outputIndex == 0) { args += {"-map", audio.outputs.first(), "-c:a:0", "aac", "-b:a:0", "128k"}; outputIndex = 1; }
                    break;
                } else {
                    args += {"-map", audio.outputs[encodedAudio.indexOf(track)], QString("-c:a:%1").arg(outputIndex), "aac", QString("-b:a:%1").arg(outputIndex), "128k"};
                    ++outputIndex;
                }
            }
            if (copiedInput >= 0) args += {"-t", timeArg(p.duration)};
            args += faststart;
            args << staged;
            ffmpeg(args, base, .9 - base, p.duration, extract ? "Export edited audio" : p.options.compress ? "Compression pass 2" : "Encode retained video");
        } else {
            // Fast copy (or untouched video): stream-copy video, cut audio to what was written.
            QString videoPath, audioPath;
            QList<Time> sectionLengths;
            for (auto r : p.ranges) sectionLengths.append(r.end - r.start);
            if (!temporalEdits(p.source, p.edits)) videoPath = p.source.path;
            else {
                QStringList segments;
                for (int i = 0; i < p.ranges.size(); ++i) {
                    const auto r = p.ranges[i];
                    const QString dest = temp.filePath(QString("video-%1.mkv").arg(i));
                    QStringList args = copySeek(p, r);
                    args += {"-i", p.source.path, "-map", QString("0:%1").arg(p.source.videoIndex), "-an", "-c:v", "copy", "-copyts",
                             "-bsf:v", "noise=drop=" + copyDrop(p, r, true)};
                    // Stop reading shortly after the section; the drop expression is exact.
                    if (r.end < p.source.duration) args += {"-to", timeArg(p.source.videoStart + r.end + Second)};
                    args << dest;
                    ffmpeg(args, .6 * i / p.ranges.size(), .6 / p.ranges.size(), r.end - r.start, "Copy retained video");
                    const auto written = packetExtents(dest, &m_cancel).value(0);
                    if (!written.valid) fail("The retained video segment is empty.");
                    if (std::abs(written.start - seconds(p.source.videoStart + r.start)) > .5 / std::max(1.0, p.source.fps()))
                        fail("A copied section does not start on its keyframe. Choose Frame accurate for this recording.");
                    sectionLengths[i] = fromSeconds(written.end - written.start);
                    if (p.ranges.size() > 1) {
                        // -copyts keeps source timestamps; Matroska then records the segment as
                        // ending at its source time and concat would insert a gap. Rebase to zero.
                        const auto rebased = temp.filePath(QString("video-%1-rebased.mkv").arg(i));
                        ffmpeg({"-i", dest, "-map", "0", "-c", "copy", rebased}, .6 * (i + 1) / p.ranges.size(), 0, r.end - r.start, "Copy retained video");
                        segments << rebased;
                    } else segments << dest;
                }
                if (segments.size() == 1) videoPath = segments.first();
                else {
                    const QString listPath = temp.filePath("video.txt");
                    QFile list(listPath);
                    if (!list.open(QIODevice::WriteOnly)) fail(list.errorString());
                    for (auto path : segments) { path.replace("'", "'\\''"); list.write(("file '" + path + "'\n").toUtf8()); }
                    list.close();
                    videoPath = temp.filePath("video.mkv");
                    ffmpeg({"-f", "concat", "-safe", "0", "-i", listPath, "-map", "0", "-c", "copy", videoPath}, .6, .02, p.duration, "Join retained video");
                }
            }
            if (!encodedAudio.isEmpty()) {
                const auto inputs = clusterRanges(p.ranges);
                const auto audio = audioGraph(p, inputs, sectionLengths, encodedAudio);
                QStringList args = clusterInputs(p, inputs);
                args += {"-filter_complex", audio.filters.join(';')};
                for (const auto &label : audio.outputs) args += {"-map", label};
                audioPath = temp.filePath("audio.mka");
                args += {"-c:a", "pcm_f32le", audioPath};
                ffmpeg(args, .62, .2, p.duration, "Prepare edited audio");
            }
            const Time videoOffset = p.source.videoStart - p.source.formatStart;
            QStringList args{"-i", videoPath};
            // FFmpeg rebases every input on its own start time. The untouched source starts
            // with its earliest stream (often audio), while edited audio starts at zero:
            // shift edited audio by the video's offset so both begin together.
            if (!audioPath.isEmpty() && videoPath == p.source.path && videoOffset != 0) args += {"-itsoffset", timeArg(videoOffset)};
            if (!audioPath.isEmpty()) args += {"-i", audioPath};
            const int audioInput = 1;
            int copiedInput = videoPath == p.source.path ? 0 : -1;
            if (copiedInput < 0 && !p.copiedAudio.isEmpty()) { copiedInput = audioPath.isEmpty() ? 1 : 2; args += {"-i", p.source.path}; }
            args += {"-map", videoPath == p.source.path ? QString("0:%1").arg(p.source.videoIndex) : "0:v:0", "-c:v", "copy"};
            if (p.edits.collapse && p.edits.included.size() > 1) args += {"-map", QString("%1:a:0").arg(audioInput), "-c:a", "aac", "-b:a", "128k"};
            else for (int j = 0; j < p.edits.included.size(); ++j) {
                const auto index = p.edits.included[j];
                const bool copy = p.copiedAudio.contains(index);
                args += {"-map", copy ? QString("%1:%2").arg(copiedInput).arg(p.source.audio[index].streamIndex) : QString("%1:a:%2").arg(audioInput).arg(encodedAudio.indexOf(index)),
                         QString("-c:a:%1").arg(j), copy ? "copy" : "aac"};
                if (!copy) args += {QString("-b:a:%1").arg(j), "128k"};
            }
            // Copied source audio is untrimmed: stop it with the last video frame. -t counts
            // from output time zero, and an untouched source's video begins at its offset.
            if (!p.copiedAudio.isEmpty()) args += {"-t", timeArg(p.duration + (videoPath == p.source.path ? videoOffset : 0))};
            args += faststart;
            args << staged;
            ffmpeg(args, .85, .1, p.duration, "Finalize output");
        }
    }
    auto json = QJsonDocument::fromJson(runTool(mediaTool("ffprobe"), {"-v", "error", "-show_streams", "-show_format", "-of", "json", staged}, &m_cancel)).object();
    auto streams = json["streams"].toArray(); int audio = 0, video = 0;
    for (auto v : streams) { auto type = v.toObject()["codec_type"].toString(); audio += type == "audio"; video += type == "video"; }
    if (audio != p.audioOutputs || video != (p.options.extractTrack >= 0 ? 0 : 1)) fail("Output verification found unexpected stream counts.");
    // Verify each stream's real start and end, not the container duration (which is
    // the longest stream and hid audio running before or after the video).
    const auto extents = packetExtents(staged, &m_cancel);
    Extent videoExtent; QList<Extent> audioExtents;
    for (auto v : streams) {
        const auto stream = v.toObject(); const auto extent = extents.value(stream["index"].toInt());
        if (stream["codec_type"].toString() == "video") videoExtent = extent; else if (stream["codec_type"].toString() == "audio") audioExtents.append(extent);
    }
    const auto &reference = p.options.extractTrack >= 0 ? (audioExtents.isEmpty() ? Extent{} : audioExtents.first()) : videoExtent;
    if (!reference.valid || std::abs(reference.end - reference.start - seconds(p.duration)) > .15)
        fail("Output duration differs from the retained timeline; output was not published.");
    // Tolerance covers AAC encoder priming/padding (1024 samples) plus rounding.
    constexpr double tolerance = .05;
    if (p.options.extractTrack < 0) for (const auto &audioExtent : audioExtents) {
        if (!audioExtent.valid || videoExtent.start - audioExtent.start > tolerance || audioExtent.end - videoExtent.end > tolerance ||
            videoExtent.end - audioExtent.end > tolerance || audioExtent.start - videoExtent.start > tolerance)
            fail(QString("Output audio (%1–%2 s) does not line up with the video (%3–%4 s); output was not published.")
                 .arg(audioExtent.start, 0, 'f', 3).arg(audioExtent.end, 0, 'f', 3).arg(videoExtent.start, 0, 'f', 3).arg(videoExtent.end, 0, 'f', 3));
    }
    if(p.options.extractTrack<0) {
        const auto videoInfo=streams.first().toObject();
        int width=p.copyVideo?p.source.width:p.edits.crop.width(),height=p.copyVideo?p.source.height:p.edits.crop.height();
        if(p.options.compress){width=int(width*p.options.scale)/2*2;height=int(height*p.options.scale)/2*2;}
        if(videoInfo["width"].toInt()!=width||videoInfo["height"].toInt()!=height)fail("Output dimensions differ from the export plan.");
        Time join=0;
        for(int i=0;i<p.ranges.size();++i){
            QStringList check{"-v","error","-xerror","-ss",timeArg(std::max(Time(0),join-Second/2)),"-i",staged,"-t","1","-map","0:v:0","-an","-f","null","-"};
            runTool(mediaTool("ffmpeg"),check,&m_cancel,60000);join+=p.ranges[i].end-p.ranges[i].start;
        }
    }
    if (m_cancel) fail("Cancelled");
    if (p.options.compress && QFileInfo(staged).size() > p.options.targetMB * 1000000) {
        if(attempt>=2)fail("Output exceeds the target after two corrections. Increase the target or reduce dimensions; the destination was preserved.");
        auto corrected=p;corrected.videoKbps=int(p.videoKbps*.9*p.options.targetMB*1000000/QFileInfo(staged).size());
        if(corrected.videoKbps<150)fail("Target cannot fit the encoded audio and video at the minimum bitrate. Increase MB; the destination was preserved.");
        emit logEvent("compression_correction",{{"attempt",attempt+1},{"actual_bytes",QFileInfo(staged).size()},{"video_kbps",corrected.videoKbps}});
        temp.remove();return execute(corrected,output,attempt+1);
    }
    const auto backup=temp.filePath("previous-output");
    const bool existing=QFileInfo::exists(output);
    if(existing && !QFile::rename(output,backup))fail("Could not preserve the previous destination before replacing it.");
    if (!QFile::rename(staged, output)) {if(existing)QFile::rename(backup,output);fail("Could not move the verified output into place.");}
    return "Saved " + output;
}
}
