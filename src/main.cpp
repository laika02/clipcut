#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QCommandLineParser>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include "media/Preview.hpp"
#include "app/PerformanceLog.hpp"
#include "app/Editor.hpp"
#include "app/FileAccess.hpp"
#include "app/UiExercise.hpp"
#include "app/Theme.hpp"
#include "app/CropExercise.hpp"
#include "app/MuteExercise.hpp"
#include "app/WindowChrome.hpp"
#include "app/KeyboardActivation.hpp"
#include "app/Runtime.hpp"
#include "app/Thumbnails.hpp"
#include <QQmlComponent>
#ifdef Q_OS_LINUX
#include <unistd.h>
#include <cerrno>
#include <cstring>
#endif

int main(int argc, char **argv) {
#ifdef Q_OS_LINUX
    // Qt's early qt.conf lookup uses the kernel's executable name (AT_EXECFN).
    // Re-exec the real file so PATH/relative/symlink launches agree everywhere.
    auto executableName=QFile::encodeName(QFileInfo("/proc/self/exe").canonicalFilePath());
    // A packaged runtime also needs its lib/ on the loader path from process start
    // (for dlopen'ed plugins and the scanner), whichever way ClipCut was launched.
    const auto packagedLib=QFileInfo(QFile::decodeName(executableName)).absolutePath()+"/lib";
    const auto loaderPath=qgetenv("LD_LIBRARY_PATH");
    if(QFile::exists(QFileInfo(packagedLib).absolutePath()+"/gst-plugin-scanner")&&QDir(packagedLib).exists()&&!loaderPath.startsWith(QFile::encodeName(packagedLib))) {
        qputenv("LD_LIBRARY_PATH",QFile::encodeName(packagedLib)+(loaderPath.isEmpty()?QByteArray():QByteArray(":")+loaderPath));
        argv[0]=executableName.data();
        ::execv(executableName.constData(),argv);
        qCritical()<<"Cannot start ClipCut from its real location:"<<std::strerror(errno);return 2;
    }
    if(!executableName.isEmpty()&&QByteArray(argv[0])!=executableName) {
        argv[0]=executableName.data();
        ::execv(executableName.constData(),argv);
        qCritical()<<"Cannot start ClipCut from its real location:"<<std::strerror(errno);return 2;
    }
    const auto runtimeDirectory=QFileInfo(QFile::decodeName(executableName)).absolutePath();
    // Packaged Linux runtime: Wayland is the supported platform (host compositor).
    if(QDir(runtimeDirectory+"/lib").exists()&&QFile::exists(runtimeDirectory+"/gst-plugin-scanner")&&!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM","wayland");
#endif
    const auto appDirectory=runtime::executableDirectory();
    runtime::isolateQt(appDirectory);
    QGuiApplication app(argc, argv);
    app.setOrganizationName("ClipCut"); app.setApplicationName("ClipCut"); app.setApplicationVersion(CLIPCUT_VERSION);
    QQuickStyle::setStyle("Basic");
    QQuickWindow::setDefaultAlphaBuffer(true);
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#else
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    const auto runtimeInfo = runtime::configureGStreamer(appDirectory);
    gst_init(nullptr, nullptr);
    QCommandLineParser parser; parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"input", "Open a recording", "path"});
    parser.addOption({"smoke-seconds", "Autoplay and exit after N seconds", "seconds"});
    parser.addOption({"screenshot", "Save a preview screenshot before exit", "path"});
    parser.addOption({"profile", "Write structured performance events and samples (JSONL)", "path"});
    parser.addOption({"theme", "Select graphite, dark-rose, or import a JSON theme", "preset-or-file"});
    parser.addOption({"exercise-preview", "Exercise rapid seeks and audio routing during a smoke run"});
    parser.addOption({"exercise-audio", "Solo each of the first three audio tracks in one-second intervals"});
    parser.addOption({"exercise-editor", "Exercise crop, edit shortcuts, palette, undo, and export; exit with test status", "output-directory"});
    parser.addOption({"exercise-files", "Exercise file browser filtering and keyboard navigation; exit with test status", "directory"});
    parser.addOption({"exercise-theme", "Exercise Appearance and verify rendered background/text/video alpha", "directory"});
    parser.addOption({"exercise-crop", "Exercise precise crop dragging, clamping and gesture undo", "directory"});
    parser.addOption({"exercise-mutes", "Exercise Ctrl-drag regions, track mute editing, preview and export", "directory"});
    parser.addOption({"probe-runtime", "Check the GStreamer runtime (sink plugin, registry, required elements) and exit"});
    parser.addOption({"startup-check", "Open the editor, wait for the embedded video item, then exit 0 (or nonzero on failure)"});
    parser.addPositionalArgument("clip","Recording to open (also supports dropping a file onto the Windows executable/shortcut).","[clip]");
    parser.process(app);
    const auto positional=parser.positionalArguments();
    if(positional.size()>1||(parser.isSet("input")&&!positional.isEmpty())){qCritical()<<"Provide one clip, either as a positional path or with --input.";return 2;}
    const auto input=parser.isSet("input")?parser.value("input"):positional.value(0);
    Preview preview;
    Editor editor(&preview);
    if(parser.isSet("probe-runtime"))return runtime::probe(runtimeInfo);
    if (!preview.sink()) { runtime::logStartupFailure(runtime::describeSinkFailure(runtimeInfo)); return 2; }
    PerformanceLog profiler(parser.value("profile"), &preview, nullptr);
    qmlRegisterType<BrowserFilter>("ClipCut",1,0,"BrowserFilter");
    FileAccess files;
    Theme appTheme;
    if(parser.isSet("theme")) {
        const auto value=parser.value("theme");
        if(value=="graphite"||value=="dark-rose")appTheme.setPreset(value);
        else {const auto error=appTheme.importTheme(QUrl::fromLocalFile(QFileInfo(value).absoluteFilePath()));if(!error.isEmpty()){qCritical().noquote()<<error;return 2;}}
    }
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("appTheme",&appTheme);
    engine.rootContext()->setContextProperty("files",&files);
    engine.rootContext()->setContextProperty("editor", &editor);
    engine.rootContext()->setContextProperty("profiler", &profiler);
    QObject::connect(&editor, &Editor::logEvent, &profiler, &PerformanceLog::event);
    QObject::connect(&app,&QCoreApplication::aboutToQuit,&preview,&Preview::stop);
    engine.rootContext()->setContextProperty("preview", &preview);
    engine.rootContext()->setContextProperty("videoComponent", runtimeInfo.videoItemImport);
    engine.rootContext()->setContextProperty("appVersion", QStringLiteral(CLIPCUT_VERSION));
    engine.addImageProvider("thumbs", new ThumbnailProvider);
    {
        // The sink plugin registers the QML video item; verify it resolves before
        // building the editor so a broken import is reported instead of a blank preview.
        QQmlComponent videoItem(&engine);
        videoItem.setData(runtimeInfo.videoItemImport.toUtf8(), QUrl("clipcut:VideoItemCheck.qml"));
        if (videoItem.isError()) {
            runtime::logStartupFailure(QString("The embedded preview's QML video item from %1 is unavailable:\n%2\nSink plugin file: %3")
                .arg(runtimeInfo.sinkName, videoItem.errorString().trimmed(), runtimeInfo.sinkPluginFile));
            return 7;
        }
    }
    QStringList qmlWarnings;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &app, [&](const QList<QQmlError> &warnings) { for (const auto &w : warnings) qmlWarnings << w.toString(); });
    engine.load(QUrl("qrc:/qml/Main.qml"));
    if (engine.rootObjects().isEmpty()) { runtime::logStartupFailure("The editor window (qrc:/qml/Main.qml) failed to load:\n" + qmlWarnings.join('\n')); return 3; }
    auto window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    enableNativeSnap(window);
    new KeyboardActivation(window);
    profiler.observeWindow(window);
    if(parser.isSet("startup-check")) {
        // Pass once the window is exposed and the embedded video item has been
        // instantiated and attached (sink reached READY on the render thread).
        auto check = new QTimer(&app);
        QObject::connect(check, &QTimer::timeout, &app, [&, check] {
            if (!preview.error().isEmpty()) {
                runtime::logStartupFailure("Embedded preview failed during startup: " + preview.error());
                check->stop(); app.exit(8); return;
            }
            if (window->isExposed() && preview.ready()) {
                qInfo().noquote() << "STARTUP OK" << runtimeInfo.sinkName << window->size();
                check->stop(); window->close(); app.exit(0);
            }
        });
        check->start(100);
        QTimer::singleShot(30000, &app, [&, check] {
            if (!check->isActive()) return;
            runtime::logStartupFailure(QString("Startup check timed out: window exposed=%1, video item attached=%2.\n%3")
                .arg(window->isExposed()).arg(preview.ready()).arg(qmlWarnings.join('\n')));
            app.exit(8);
        });
    }
    if(parser.isSet("exercise-files"))exerciseFiles(window,parser.value("exercise-files"),&profiler);
    if(parser.isSet("exercise-theme"))exerciseTheme(window,&appTheme,&preview,parser.value("exercise-theme"),&profiler,!input.isEmpty());
    if(parser.isSet("exercise-crop"))exerciseCrop(window,&editor,&preview,parser.value("exercise-crop"),&profiler);
    if(parser.isSet("exercise-mutes")){exerciseMutes(window,&editor,&preview,parser.value("exercise-mutes"),&profiler);QTimer::singleShot(120000,&app,[&]{app.exit(43);});}
    if(parser.isSet("exercise-editor")) { exerciseEditor(window,&editor,&preview,parser.value("exercise-editor"));QTimer::singleShot(180000,&app,[&]{app.exit(22);}); }
    if(!input.isEmpty()) {
        const auto url=QUrl(input);
        editor.open(url.isLocalFile()?url:QUrl::fromLocalFile(QFileInfo(input).absoluteFilePath()));
    }
    if (parser.isSet("smoke-seconds")) {
        QObject::connect(&preview, &Preview::durationChanged, &app, [&] { if(preview.duration()>0)preview.play(true); });
        QObject::connect(&preview, &Preview::errorChanged, &app, [&] { if (!preview.error().isEmpty()) app.exit(4); });
        QTimer::singleShot(parser.value("smoke-seconds").toInt() * 1000, &app, [&] {
            if (parser.isSet("screenshot")) window->grabWindow().save(parser.value("screenshot"));
            qInfo() << "SMOKE" << preview.position() << preview.presented() << preview.duration();
            // Playback must have advanced and decoded frames must have reached the sink.
            app.exit(preview.duration() > 0 && preview.presented() > 0 && preview.position() > 0 && preview.error().isEmpty() ? 0 : 5);
        });
    }
    if (parser.isSet("exercise-preview")) {
        auto exercise = new QTimer(&app);
        QObject::connect(exercise, &QTimer::timeout, &app, [&, step = 0]() mutable {
            if (preview.duration() <= 0) return;
            if (step == 0) preview.play(false);
            if (step < 24) preview.seek(std::fmod(step * 0.731, std::max(0.2, preview.duration() - 0.5)), false);
            if (step == 24) { preview.seek(2.133, true); preview.route(1, {0, 1, 2}); }
            if (step == 32) { preview.play(true); preview.route(-1, {0, 1, 2}); exercise->stop(); }
            ++step;
        });
        QTimer::singleShot(1500, exercise, [exercise] { exercise->start(60); });
    }
    if(parser.isSet("exercise-audio")) {
        QObject::connect(&preview,&Preview::durationChanged,&app,[&] {
            if(preview.duration()<=0)return;
            preview.route(0,{0,1,2});
            QTimer::singleShot(1000,&preview,[&]{preview.route(1,{0,1,2});});
            QTimer::singleShot(2000,&preview,[&]{preview.route(2,{0,1,2});});
            QTimer::singleShot(3000,&preview,[&]{preview.route(-1,{0,2});});
        });
    }
    return app.exec();
}
