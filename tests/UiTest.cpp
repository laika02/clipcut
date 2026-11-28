// Loads the real QML offscreen against stub editor/preview objects (tests/ui) and
// fails on any QML warning: catches broken bindings, missing ids and properties,
// and type errors in every dialog without a GStreamer runtime. Set
// CLIPCUT_UI_SHOTS=<directory> to save a screenshot of each state for review.
#include <QtTest>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QProcess>
#include <QStandardPaths>
#include <memory>
#include "app/FileAccess.hpp"
#include "app/Theme.hpp"
#include "app/Thumbnails.hpp"

namespace {
QStringList warnings;
QtMessageHandler previous = nullptr;
void collect(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    const QString file = QString::fromUtf8(context.file ? context.file : "");
    if (type != QtDebugMsg && type != QtInfoMsg && (file.endsWith(".qml") || message.contains(".qml")))
        warnings << message;
    if (previous) previous(type, context, message);
}
}

class UiTest : public QObject {
    Q_OBJECT
    QQmlApplicationEngine *engine = nullptr;
    QQuickWindow *window = nullptr;
    QObject *editor = nullptr;
    Theme theme;
    FileAccess files;

    QObject *stub(const QString &name) {
        QQmlComponent component(engine, QUrl::fromLocalFile(CLIPCUT_SOURCE_DIR "/tests/ui/" + name + ".qml"));
        auto object = component.create();
        if (!object) qFatal("%s", qPrintable(component.errorString()));
        object->setParent(this);
        return object;
    }
    void settle(int ms = 150) {
        QTest::qWait(ms);
        QCoreApplication::processEvents();
    }
    void shot(const QString &name) {
        const auto directory = qEnvironmentVariable("CLIPCUT_UI_SHOTS");
        if (directory.isEmpty()) return;
        QDir().mkpath(directory);
        window->grabWindow().save(directory + "/" + name + ".png");
    }
    QObject *named(const char *name) {
        auto object = window->findChild<QObject *>(name);
        if (!object) qWarning("UiTest: no object named %s.qml", name);
        return object;
    }
    void verifyClean() {
        const auto found = warnings;
        warnings.clear();
        QVERIFY2(found.isEmpty(), qPrintable(found.join('\n')));
    }

private slots:
    void initTestCase() {
        previous = qInstallMessageHandler(collect);
        engine = new QQmlApplicationEngine(this);
        engine->addImageProvider("thumbs", new ThumbnailProvider);
        editor = stub("EditorStub");
        auto context = engine->rootContext();
        context->setContextProperty("appTheme", &theme);
        context->setContextProperty("files", &files);
        context->setContextProperty("editor", editor);
        context->setContextProperty("profiler", stub("ProfilerStub"));
        context->setContextProperty("preview", stub("PreviewStub"));
        context->setContextProperty("videoComponent", "import QtQuick\nRectangle { color: \"#203040\" }");
        context->setContextProperty("appVersion", QStringLiteral(CLIPCUT_VERSION));
        engine->load(QUrl::fromLocalFile(CLIPCUT_SOURCE_DIR "/qml/Main.qml"));
        QVERIFY(!engine->rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        QVERIFY(window);
        window->resize(1180, 780);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        settle(400);
    }
    void editorLoaded() {
        shot("editor");
        verifyClean();
    }
    void dialogs_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("tab");
        for (const auto &name : {"exportSheet", "outputNameDialog", "replaceOutputDialog", "exportDetails", "warningDialog", "commandPalette"})
            QTest::newRow(name) << QString(name) << -1;
        for (int tab = 0; tab < 4; ++tab) QTest::newRow(qPrintable(QString("settings tab %1").arg(tab))) << QString("settingsDialog") << tab;
    }
    void dialogs() {
        QFETCH(QString, name);
        QFETCH(int, tab);
        auto dialog = named(qPrintable(name));
        QVERIFY(dialog);
        if (tab >= 0) {
            auto tabs = named("settingsTabs");
            QVERIFY(tabs);
            tabs->setProperty("currentIndex", tab);
        }
        QMetaObject::invokeMethod(dialog, "open");
        settle(350);
        QVERIFY(dialog->property("opened").toBool());
        shot(tab >= 0 ? QString("settings-%1").arg(tab) : name);
        QMetaObject::invokeMethod(dialog, "close");
        settle(300);
        verifyClean();
    }
    void emptyStateAndRecent() {
        auto state = editor->property("state").toMap();
        state["loaded"] = false;
        state["tracks"] = QVariantList{};
        state["exportState"] = "";
        editor->setProperty("state", state);
        settle(300);
        shot("empty");
        verifyClean();
    }
    void exportRunning() {
        auto state = editor->property("state").toMap();
        state["loaded"] = true;
        state["exportState"] = "running";
        editor->setProperty("state", state);
        editor->property("job").value<QObject *>()->setProperty("running", true);
        settle(300);
        shot("export-running");
        verifyClean();
    }
    void thumbnailProvider() {
        // A real frame through image://thumbs, from a path with spaces.
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("ffmpeg is required");
        QTemporaryDir media;
        const auto path = media.filePath("clip with spaces & 100%.mkv");
        QProcess make;
        make.start(ffmpeg, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=320x240:r=30:d=3", "-c:v", "libx264", "-pix_fmt", "yuv420p", path});
        QVERIFY(make.waitForFinished(60000) && make.exitCode() == 0);
        QQmlComponent component(engine);
        component.setData("import QtQuick\nImage { asynchronous: true; sourceSize.height: 90 }", QUrl());
        std::unique_ptr<QObject> image(component.create());
        QVERIFY2(image, qPrintable(component.errorString()));
        QJSEngine &js = *engine;
        const auto encoded = js.evaluate("encodeURIComponent").call({path}).toString();
        image->setProperty("source", QUrl("image://thumbs/1.50|0|" + encoded));
        QTRY_VERIFY_WITH_TIMEOUT(image->property("status").toInt() != 2 /* Loading */, 20000);
        QCOMPARE(image->property("status").toInt(), 1 /* Ready */);
        QCOMPARE(image->property("implicitHeight").toInt(), 90);
        verifyClean();
    }
    void cleanupTestCase() {
        delete engine;  // before the context objects it binds to
        engine = nullptr;
        qInstallMessageHandler(previous);
    }
};

int main(int argc, char **argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    // Keep settings, themes and caches written by the UI out of the user's profile.
    QTemporaryDir profile;
    for (const char *name : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) qputenv(name, profile.path().toUtf8());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app(argc, argv);
    app.setOrganizationName("ClipCutUiTest");
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<BrowserFilter>("ClipCut", 1, 0, "BrowserFilter");
    UiTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "UiTest.moc"
