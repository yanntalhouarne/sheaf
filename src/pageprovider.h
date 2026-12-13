#pragma once

#include <QCache>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QString>
#include <QThreadPool>

#include <memory>

struct RenderSourceEntry {
    QString path;
    bool isImage = false;
};

struct RenderRegistry {
    QMutex mutex;
    int generation = 0;
    QHash<int, RenderSourceEntry> sources;
    // Bounded decoded thumbnail cache (~48 MB) so scrolling and duplicating stay instant.
    QCache<QString, QImage> cache{48 * 1024 * 1024};
};

// Renders PDF pages and imported images off the GUI thread.
// Image ids are "<generation>/<sourceId>/<sourcePage>/<width>".
class PageProvider : public QQuickAsyncImageProvider {
public:
    PageProvider();
    ~PageProvider() override;

    int registerSource(const QString &path, bool isImage);
    void resetSources();
    int generation() const;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

private:
    std::shared_ptr<RenderRegistry> m_registry;
    QThreadPool m_pool;
    int m_nextSourceId = 1;
};
