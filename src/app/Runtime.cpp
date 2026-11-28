#include "app/Runtime.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>
#include <gst/gst.h>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace runtime {

namespace {

#ifdef Q_OS_WIN
constexpr auto kScanner = "gst-plugin-scanner.exe";
constexpr auto kSink = "qml6d3d11sink";
constexpr auto kSinkFile = "libgstqt6d3d11.dll";
constexpr auto kSinkPlugin = "qt6d3d11";
constexpr auto kVideoItem = "import QtQuick; import org.freedesktop.gstreamer.Qt6D3D11VideoItem 1.0; GstD3D11Qt6VideoItem {}";
const QStringList kPlatformElements = {"d3d11upload", "d3d11convert", "wasapi2sink"};
#else
constexpr auto kScanner = "gst-plugin-scanner";
constexpr auto kSink = "qml6glsink";
constexpr auto kSinkFile = "libgstqml6.so";
constexpr auto kSinkPlugin = "qml6";
constexpr auto kVideoItem = "import QtQuick; import org.freedesktop.gstreamer.Qt6GLVideoItem 1.0; GstGLQt6VideoItem {}";
const QStringList kPlatformElements = {"glupload", "glcolorconvert"};
#endif
// Elements the preview pipeline and its decoders depend on, on every platform.
const QStringList kCommonElements = {"uridecodebin", "decodebin", "typefind", "queue", "capsfilter", "audiomixer",
                                     "audioconvert", "audioresample", "volume", "autoaudiosink", "fakesink",
                                     "filesink", "matroskademux", "qtdemux", "avdec_h264", "avdec_aac"};

// Inherited variables that would redirect Qt plugin/QML lookup to another installation.
const char *const kQtSearchVariables[] = {"QT_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH",
                                          "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QUICK_CONTROLS_STYLE_PATH"};

void setBoth(const char *name, const QByteArray &value)
{
    // GStreamer prefers the _1_0 variant, so set both to prevent an inherited
    // _1_0 value from overriding the packaged one.
    qputenv(name, value);
    qputenv(QByteArray(name) + "_1_0", value);
}

bool isBundled(const QString &appDir)
{
    return QDir(appDir + "/gstreamer").exists() && QFile::exists(appDir + "/" + kScanner);
}

// The packaging step writes runtime-id (a digest of the bundled libraries and
// plugins). Fall back to plugin names/sizes/mtimes for unstamped bundles.
QString runtimeIdentity(const QString &appDir)
{
    QFile stamp(appDir + "/runtime-id");
    if (stamp.open(QIODevice::ReadOnly)) {
        const auto id = QString::fromLatin1(stamp.readAll()).trimmed();
        if (!id.isEmpty()) return id.left(16);
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QStringList entries;
    for (const auto &dir : {appDir + "/gstreamer", appDir + "/lib", appDir}) {
        for (const auto &file : QDir(dir).entryInfoList(QDir::Files, QDir::Name))
            entries << QString("%1|%2|%3").arg(file.absoluteFilePath()).arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch());
    }
    hash.addData(entries.join('\n').toUtf8());
    return QString::fromLatin1(hash.result().toHex().left(16));
}

QString exists(const QString &path) { return QFileInfo::exists(path) ? "present" : "MISSING"; }

QString loaderError(const QString &file)
{
    QStringList lines;
#ifdef Q_OS_WIN
    // LoadLibrary's own error code is the most precise Windows signal
    // (e.g. 127 ERROR_PROC_NOT_FOUND for a missing exported symbol).
    const auto wide = QDir::toNativeSeparators(file).toStdWString();
    if (HMODULE module = LoadLibraryExW(wide.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) {
        FreeLibrary(module);
        lines << "Windows loader: the DLL and its dependencies load.";
    } else {
        const DWORD code = GetLastError();
        wchar_t *text = nullptr;
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, code, 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
        lines << QString("Windows loader: error %1: %2").arg(code).arg(text ? QString::fromWCharArray(text).trimmed() : QString());
        if (text) LocalFree(text);
        if (code == ERROR_PROC_NOT_FOUND)
            lines << "A dependency DLL lacks a symbol the plugin imports: the plugin and the bundled runtime "
                     "DLLs (libstdc++-6.dll, Qt, GStreamer) come from different builds.";
    }
#endif
    GError *error = nullptr;
    if (GstPlugin *plugin = gst_plugin_load_file(QFile::encodeName(file).constData(), &error)) {
        lines << QString("GStreamer loader: plugin '%1' loads.").arg(gst_plugin_get_name(plugin));
        gst_object_unref(plugin);
    } else {
        lines << QString("GStreamer loader: %1").arg(error ? QString::fromUtf8(error->message) : "unknown error");
        g_clear_error(&error);
    }
    return lines.join('\n');
}

} // namespace

QString executableDirectory()
{
#ifdef Q_OS_WIN
    wchar_t buffer[32768];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, DWORD(std::size(buffer)));
    return QFileInfo(QString::fromWCharArray(buffer, int(length))).absolutePath();
#else
    return QFileInfo(QFileInfo("/proc/self/exe").canonicalFilePath()).absolutePath();
#endif
}

void isolateQt(const QString &appDir)
{
    if (!isBundled(appDir)) return;
    // qt.conf next to the executable then provides the only plugin/QML paths.
    for (const auto *name : kQtSearchVariables) qunsetenv(name);
}

Info configureGStreamer(const QString &appDir)
{
    Info info;
    info.appDir = appDir;
    info.bundled = isBundled(appDir);
    info.sinkName = kSink;
    info.sinkPluginName = kSinkPlugin;
    info.videoItemImport = kVideoItem;
    if (info.bundled) {
        info.pluginDir = QDir::toNativeSeparators(appDir + "/gstreamer");
        info.scanner = QDir::toNativeSeparators(appDir + "/" + kScanner);
        info.runtimeId = runtimeIdentity(appDir);
        const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QDir().mkpath(cache);
        // One registry per runtime: an upgraded or rebuilt bundle never reuses a
        // registry that cached (or blacklisted) another build's plugins.
        const auto name = "gstreamer-registry-" + info.runtimeId + ".bin";
        info.registry = QDir::toNativeSeparators(cache + "/" + name);
        for (const auto &stale : QDir(cache).entryList({"gstreamer-registry*.bin"}, QDir::Files))
            if (stale != name) QFile::remove(cache + "/" + stale);
        setBoth("GST_PLUGIN_SYSTEM_PATH", QFile::encodeName(info.pluginDir));
        setBoth("GST_PLUGIN_PATH", QByteArray());
        setBoth("GST_PLUGIN_SCANNER", QFile::encodeName(info.scanner));
        setBoth("GST_REGISTRY", QFile::encodeName(info.registry));
        qunsetenv("GST_REGISTRY_FORK");    // always scan through the packaged scanner
        qunsetenv("GST_REGISTRY_UPDATE");  // let GStreamer refresh changed plugins
        qunsetenv("GST_REGISTRY_DISABLE");
#ifdef Q_OS_LINUX
        // The scanner is a separate process: give it the packaged libraries.
        const auto previous = qgetenv("LD_LIBRARY_PATH");
        const auto lib = QFile::encodeName(appDir + "/lib");
        if (!previous.startsWith(lib)) qputenv("LD_LIBRARY_PATH", lib + (previous.isEmpty() ? QByteArray() : ":" + previous));
#endif
        info.sinkPluginFile = QDir::toNativeSeparators(appDir + "/gstreamer/" + kSinkFile);
    } else {
        // Development tree: plugins built by packaging/build-linux-deps.sh (or the
        // Windows sink beside the executable) take precedence over system plugins.
        const auto local = QDir(appDir).absoluteFilePath("../.deps/gstreamer");
        if (QFileInfo::exists(local)) {
            const auto old = qgetenv("GST_PLUGIN_PATH");
            qputenv("GST_PLUGIN_PATH", QFile::encodeName(local) + (old.isEmpty() ? QByteArray() : QByteArray(1, QDir::listSeparator().toLatin1()) + old));
            info.pluginDir = local;
            info.sinkPluginFile = QDir::toNativeSeparators(local + "/" + kSinkFile);
        } else {
            info.pluginDir = QString::fromLocal8Bit(qgetenv("GST_PLUGIN_PATH"));
            info.sinkPluginFile = QDir::toNativeSeparators(appDir + "/" + kSinkFile);
        }
        info.scanner = QString::fromLocal8Bit(qgetenv("GST_PLUGIN_SCANNER"));
        info.registry = QString::fromLocal8Bit(qgetenv("GST_REGISTRY"));
    }
    return info;
}

QString describeSinkFailure(const Info &info)
{
    QStringList lines;
    lines << QString("The required GStreamer video sink '%1' is unavailable, so the embedded Qt Quick preview cannot start.").arg(info.sinkName);
    lines << QString("Runtime: %1").arg(info.bundled ? "packaged (" + info.runtimeId + ")" : "development tree");
    lines << QString("Plugin directory: %1 (%2)").arg(info.pluginDir.isEmpty() ? "<system default>" : info.pluginDir,
                                                     info.pluginDir.isEmpty() ? "n/a" : exists(info.pluginDir));
    lines << QString("Sink plugin file: %1 (%2)").arg(info.sinkPluginFile, exists(info.sinkPluginFile));
    lines << QString("Plugin scanner: %1 (%2)").arg(info.scanner.isEmpty() ? "<GStreamer default>" : info.scanner,
                                                   info.scanner.isEmpty() ? "n/a" : exists(info.scanner));
    lines << QString("Registry: %1 (%2)").arg(info.registry.isEmpty() ? "<GStreamer default>" : info.registry,
                                             info.registry.isEmpty() ? "n/a" : exists(info.registry));
    if (GstPlugin *cached = gst_registry_find_plugin(gst_registry_get(), info.sinkPluginName.toUtf8().constData())) {
        if (GST_OBJECT_FLAG_IS_SET(cached, GST_PLUGIN_FLAG_BLACKLISTED))
            lines << "Registry: the sink plugin is blacklisted because it failed to load during the last scan.";
        gst_object_unref(cached);
    } else {
        lines << QString("Registry: no plugin named '%1' was registered.").arg(info.sinkPluginName);
    }
    if (QFileInfo::exists(info.sinkPluginFile)) lines << loaderError(info.sinkPluginFile);
    else lines << "The sink plugin file is missing from the runtime. Rebuild or re-extract the package.";
    return lines.join('\n');
}

QString startupLogPath()
{
    auto dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return QDir::toNativeSeparators(dir + "/startup.log");
}

QString logStartupFailure(const QString &message)
{
    const auto path = startupLogPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&file);
        out << "[" << QDateTime::currentDateTime().toString(Qt::ISODateWithMs) << "] ClipCut "
            << QCoreApplication::applicationVersion() << " startup failure\n" << message << "\n\n";
    }
    const auto text = (message + "\nStartup log: " + path + "\n").toLocal8Bit();
    std::fputs(text.constData(), stderr);
    std::fflush(stderr);
    return path;
}

int probe(const Info &info)
{
    QTextStream out(stdout);
    bool ok = true;
    out << "runtime: " << (info.bundled ? "packaged " + info.runtimeId : QString("development")) << "\n";
    out << "plugin-dir: " << info.pluginDir << "\n" << "scanner: " << info.scanner << "\n";
    QFileInfo registry(info.registry);
    const bool registryOk = info.registry.isEmpty() || (registry.exists() && registry.size() > 0);
    out << "registry: " << info.registry << (registryOk ? " (written)" : " (NOT WRITTEN)") << "\n";
    ok &= registryOk;
    // Load the sink plugin file directly: proves it and its dependencies resolve.
    out << "sink-plugin: " << info.sinkPluginFile << "\n";
    const auto loaded = QFileInfo::exists(info.sinkPluginFile) ? loaderError(info.sinkPluginFile) : QString("GStreamer loader: file missing");
    out << loaded << "\n";
    ok &= loaded.contains("GStreamer loader: plugin") && !loaded.contains("Windows loader: error");
    QStringList missing;
    for (const auto &name : QStringList{info.sinkName} + kPlatformElements + kCommonElements) {
        GstElementFactory *factory = gst_element_factory_find(name.toUtf8().constData());
        if (!factory) { missing << name; continue; }
        GstPlugin *plugin = gst_plugin_feature_get_plugin(GST_PLUGIN_FEATURE(factory));
        const auto file = plugin && gst_plugin_get_filename(plugin) ? QString::fromUtf8(gst_plugin_get_filename(plugin)) : QString();
        out << "element " << name << ": " << file << "\n";
        // In a package every element must come from the bundle, never the host.
        if (info.bundled && !QDir::toNativeSeparators(file).startsWith(info.pluginDir)) {
            out << "  ERROR: loaded from outside the bundle\n"; ok = false;
        }
        if (plugin) gst_object_unref(plugin);
        gst_object_unref(factory);
    }
    if (!missing.isEmpty()) { out << "missing elements: " << missing.join(", ") << "\n"; ok = false; }
    if (GstElement *sink = gst_element_factory_make(info.sinkName.toUtf8().constData(), nullptr)) gst_object_unref(gst_object_ref_sink(sink));
    else { out << "ERROR: " << info.sinkName << " could not be instantiated\n"; ok = false; }
    out << (ok ? "PROBE OK" : "PROBE FAILED") << "\n";
    out.flush();
    return ok ? 0 : 9;
}

} // namespace runtime
