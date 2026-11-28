#include "Thumbnails.hpp"
#include "export/Export.hpp"
#include <QImage>
#include <QRunnable>
#include <QThreadPool>
#include <QUrl>

namespace {
class Response : public QQuickImageResponse, public QRunnable {
public:
    Response(const QString &id, const QSize &size) : m_id(id), m_size(size) { setAutoDelete(false); }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }
    void run() override {
        // The id may arrive with its separators percent-encoded: decode once, then
        // split on the first two '|' (the path itself may contain one).
        const QString id = QUrl::fromPercentEncoding(m_id.toUtf8());
        const int first = id.indexOf('|'), second = id.indexOf('|', first + 1);
        const double at = id.left(first).toDouble(), offset = id.mid(first + 1, second - first - 1).toDouble();
        const QString path = second > 0 ? id.mid(second + 1) : QString();
        const int height = m_size.height() > 0 ? m_size.height() : 90;
        try {
            const auto bytes = clipcut::runTool(clipcut::mediaTool("ffmpeg"),
                {"-v", "error", "-ss", QString::number(std::max(0.0, at + offset), 'f', 3), "-i", path, "-map", "0:v:0", "-frames:v", "1",
                 "-vf", QString("scale=-2:%1").arg(height), "-f", "image2pipe", "-c:v", "bmp", "pipe:1"},
                nullptr, 15000);
            m_image = QImage::fromData(bytes, "BMP");
            if (m_image.isNull()) m_error = "No frame at this position.";
        } catch (const std::exception &error) {
            m_error = QString::fromUtf8(error.what());
        }
        emit finished();
    }
private:
    QString m_id, m_error;
    QSize m_size;
    QImage m_image;
};
// Hovering issues many requests; keep FFmpeg processes bounded.
QThreadPool &pool() {
    static QThreadPool instance;
    instance.setMaxThreadCount(2);
    return instance;
}
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    auto response = new Response(id, requestedSize);
    pool().start(response);
    return response;
}
