#pragma once
#include <QQuickAsyncImageProvider>

// image://thumbs/<seconds>|<offset>|<path>: one frame of <path> at editor time
// <seconds> (the video timeline; <offset> is the video start on the container's
// timeline), decoded by FFmpeg off the GUI thread. Used for timeline hover previews.
class ThumbnailProvider : public QQuickAsyncImageProvider {
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};
