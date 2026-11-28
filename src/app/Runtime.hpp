#pragma once
#include <QString>
#include <QStringList>

// Packaged-runtime discovery, isolation and startup diagnostics.
//
// A packaged build has a gstreamer/ plugin directory and the plugin scanner next
// to the executable. For those builds ClipCut ignores development Qt/GStreamer
// installations: Qt plugin/QML search paths come only from the bundled qt.conf,
// GStreamer loads plugins only from the bundle through the bundled scanner, and
// the registry cache is per runtime (rebuilt when the bundled runtime changes).
// Development-tree launches keep their existing behaviour.
namespace runtime {

struct Info {
    bool bundled = false;
    QString appDir;
    QString pluginDir;      // bundled or development GStreamer plugin directory
    QString scanner;        // gst-plugin-scanner used for registry updates
    QString registry;       // GStreamer registry cache file
    QString runtimeId;      // identity of the bundled runtime (packaging stamp)
    QString sinkName;       // qml6glsink / qml6d3d11sink
    QString sinkPluginFile; // file that provides the sink
    QString sinkPluginName; // GStreamer plugin name of that file
    QString videoItemImport;
};

// Directory of the running executable, usable before QCoreApplication exists.
QString executableDirectory();

// Before QGuiApplication: removes inherited Qt search paths that would let a
// development Qt override the bundled one. No-op outside a packaged runtime.
void isolateQt(const QString &appDir);

// After QCoreApplication (for per-user cache paths), before gst_init().
Info configureGStreamer(const QString &appDir);

// Actionable text for a missing sink: sink, plugin directory, scanner, registry
// and the loader error obtained by loading the plugin file directly.
QString describeSinkFailure(const Info &info);

// Appends a timestamped critical startup error to the per-user startup log and
// echoes it to stderr. Returns the log path.
QString logStartupFailure(const QString &message);
QString startupLogPath();

// --probe-runtime: verify the sink plugin loads, the registry was built and the
// required elements are discoverable. Prints a report; returns an exit code.
int probe(const Info &info);

} // namespace runtime
