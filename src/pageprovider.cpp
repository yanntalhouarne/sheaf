#include "pageprovider.h"

#include <QRunnable>

#include "pdfops.h"

namespace {

class PageResponse final : public QQuickImageResponse, public QRunnable {
public:
    PageResponse(std::shared_ptr<RenderRegistry> registry, int generation, int sourceId, int sourcePage, int width)
        : m_registry(std::move(registry)),
          m_generation(generation),
          m_sourceId(sourceId),
          m_sourcePage(sourcePage),
          m_width(width) {
        setAutoDelete(false);
    }

    QQuickTextureFactory *textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    void run() override {
        render();
        emit finished();
    }

private:
    void render() {
        const QString cacheKey = QString("%1/%2/%3/%4")
                                     .arg(m_generation)
                                     .arg(m_sourceId)
                                     .arg(m_sourcePage)
                                     .arg(m_width);
        RenderSourceEntry entry;
        {
            QMutexLocker lock(&m_registry->mutex);
            if (m_generation != m_registry->generation)
                return;
            if (const QImage *cached = m_registry->cache.object(cacheKey)) {
                m_image = *cached;
                return;
            }
            if (!m_registry->sources.contains(m_sourceId))
                return;
            entry = m_registry->sources.value(m_sourceId);
        }

        m_image = pdfops::renderPageImage(entry.path, entry.isImage, m_sourcePage, m_width, 0);
        if (m_image.isNull())
            return;

        QMutexLocker lock(&m_registry->mutex);
        if (m_generation == m_registry->generation) {
            const int cost = static_cast<int>(std::max<qsizetype>(1, m_image.sizeInBytes()));
            m_registry->cache.insert(cacheKey, new QImage(m_image), cost);
        }
    }

    std::shared_ptr<RenderRegistry> m_registry;
    int m_generation;
    int m_sourceId;
    int m_sourcePage;
    int m_width;
    QImage m_image;
};

} // namespace

PageProvider::PageProvider() : m_registry(std::make_shared<RenderRegistry>()) {
    // One worker thread keeps Poppler renders serialized and memory predictable.
    m_pool.setMaxThreadCount(1);
}

PageProvider::~PageProvider() {
    m_pool.clear();
    m_pool.waitForDone();
}

int PageProvider::registerSource(const QString &path, bool isImage) {
    QMutexLocker lock(&m_registry->mutex);
    for (auto it = m_registry->sources.cbegin(); it != m_registry->sources.cend(); ++it) {
        if (it.value().path == path && it.value().isImage == isImage)
            return it.key();
    }
    const int id = m_nextSourceId++;
    m_registry->sources.insert(id, {path, isImage});
    return id;
}

void PageProvider::resetSources() {
    QMutexLocker lock(&m_registry->mutex);
    ++m_registry->generation;
    m_registry->sources.clear();
    m_registry->cache.clear();
    m_nextSourceId = 1;
}

int PageProvider::generation() const {
    QMutexLocker lock(&m_registry->mutex);
    return m_registry->generation;
}

QQuickImageResponse *PageProvider::requestImageResponse(const QString &id, const QSize &) {
    const QStringList parts = id.split(QLatin1Char('/'));
    auto *response = new PageResponse(
        m_registry,
        parts.value(0).toInt(),
        parts.value(1).toInt(),
        parts.value(2).toInt(),
        parts.value(3).toInt());
    m_pool.start(response);
    return response;
}
