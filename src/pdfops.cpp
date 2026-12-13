#include "pdfops.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTransform>

#include <poppler-qt6.h>
#include <qpdf/Pipeline.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>
#include <qpdf/QPDFWriter.hh>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace pdfops {

namespace {

constexpr int MaxRenderWidth = 4000;
// Standard Letter box in PDF points so imported phone photos fit sensibly beside document pages.
constexpr qreal TargetBoxShortPt = 612.0;
constexpr qreal TargetBoxLongPt = 792.0;

// Streams QPDFWriter output straight into a QSaveFile so large documents never
// double-buffer in RAM and saving onto an open source file remains atomic.
class QPDF_DLL_CLASS SaveFilePipeline final : public Pipeline {
public:
    explicit SaveFilePipeline(QSaveFile &file) : Pipeline("QSaveFile", nullptr), m_file(file) {}

    void write(unsigned char const *data, size_t len) override {
        if (len == 0)
            return;
        const qint64 written = m_file.write(reinterpret_cast<const char *>(data), static_cast<qint64>(len));
        if (written != static_cast<qint64>(len))
            throw std::runtime_error(m_file.errorString().toStdString());
    }

    void finish() override {}

private:
    QSaveFile &m_file;
};

QSizeF imagePageSizePoints(const QSize &pixels) {
    if (pixels.isEmpty())
        return {TargetBoxShortPt, TargetBoxLongPt};
    const bool landscape = pixels.width() > pixels.height();
    const qreal boxW = landscape ? TargetBoxLongPt : TargetBoxShortPt;
    const qreal boxH = landscape ? TargetBoxShortPt : TargetBoxLongPt;
    const qreal scale = std::min(boxW / pixels.width(), boxH / pixels.height());
    return {std::max<qreal>(36.0, pixels.width() * scale), std::max<qreal>(36.0, pixels.height() * scale)};
}

QByteArray imageToSinglePagePdf(const QString &imagePath, qreal widthPt, qreal heightPt, QString *error) {
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        if (error)
            *error = QString("Could not read image %1: %2").arg(imagePath, reader.errorString());
        return {};
    }

    QByteArray pdfBytes;
    QBuffer buffer(&pdfBytes);
    if (!buffer.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("Could not open memory buffer for image conversion.");
        return {};
    }

    QPdfWriter writer(&buffer);
    writer.setResolution(300);
    QPageSize pageSize(QSizeF(widthPt, heightPt), QPageSize::Point, QString(), QPageSize::ExactMatch);
    writer.setPageLayout(QPageLayout(pageSize, QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Point));

    QPainter painter(&writer);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QRect(0, 0, writer.width(), writer.height()), image);
    painter.end();
    buffer.close();
    return pdfBytes;
}

// Page visible geometry (CropBox clipped to MediaBox, rotated by /Rotate).
// Form XObject stamping matrix adapted from Omarchy's Signed (MIT License).
struct PageGeometry {
    double llx = 0, lly = 0, urx = 612, ury = 792;
    int rotate = 0;

    double width() const { return urx - llx; }
    double height() const { return ury - lly; }
    QSizeF displaySize() const {
        return (rotate % 180 != 0) ? QSizeF(height(), width()) : QSizeF(width(), height());
    }
};

QPDFObjectHandle::Rectangle boxRect(QPDFObjectHandle box) {
    if (box.isRectangle()) {
        const auto r = box.getArrayAsRectangle();
        return {std::min(r.llx, r.urx), std::min(r.lly, r.ury), std::max(r.llx, r.urx), std::max(r.lly, r.ury)};
    }
    return {0, 0, 612, 792};
}

PageGeometry readPageGeometry(QPDFPageObjectHelper &page) {
    const auto media = boxRect(page.getMediaBox());
    const auto crop = boxRect(page.getCropBox());

    PageGeometry g;
    g.llx = std::max(media.llx, crop.llx);
    g.lly = std::max(media.lly, crop.lly);
    g.urx = std::min(media.urx, crop.urx);
    g.ury = std::min(media.ury, crop.ury);
    if (g.urx <= g.llx || g.ury <= g.lly) {
        g.llx = media.llx;
        g.lly = media.lly;
        g.urx = media.urx;
        g.ury = media.ury;
    }

    const auto rotAttr = page.getAttribute("/Rotate", false);
    if (rotAttr.isInteger()) {
        const int deg = ((rotAttr.getIntValueAsInt() % 360) + 360) % 360;
        if (deg % 90 == 0)
            g.rotate = deg;
    }
    return g;
}

QString overlayMatrix(const PageGeometry &g, double overlayHeight) {
    double a = 1, b = 0, c = 0, d = 1, e = g.llx, f = g.ury - overlayHeight;
    switch (g.rotate) {
    case 90:  a = 0;  b = 1;  c = -1; d = 0;  e = g.llx + overlayHeight; f = g.lly;                 break;
    case 180: a = -1; b = 0;  c = 0;  d = -1; e = g.urx;                 f = g.lly + overlayHeight; break;
    case 270: a = 0;  b = -1; c = 1;  d = 0;  e = g.urx - overlayHeight; f = g.ury;                 break;
    default:  break;
    }
    auto fmt = [](double v) { return QString::number(v, 'f', 4); };
    return QStringLiteral("%1 %2 %3 %4 %5 %6").arg(fmt(a), fmt(b), fmt(c), fmt(d), fmt(e), fmt(f));
}

QByteArray renderStampOverlayPdf(const QList<PageSpec> &pages, const QList<PageGeometry> &geoms,
                                 QList<int> *stampedIndices) {
    stampedIndices->clear();
    for (int i = 0; i < pages.size() && i < geoms.size(); ++i) {
        if (!pages.at(i).stamps.isEmpty())
            stampedIndices->append(i);
    }
    if (stampedIndices->isEmpty())
        return {};

    auto makePageSize = [&](int pageIdx) {
        const QSizeF sz = geoms.at(pageIdx).displaySize();
        return QPageSize(QSizeF(std::ceil(sz.width()), std::ceil(sz.height())), QPageSize::Point,
                         QString(), QPageSize::ExactMatch);
    };

    QByteArray pdfBytes;
    QBuffer buffer(&pdfBytes);
    if (!buffer.open(QIODevice::WriteOnly))
        return {};

    QPdfWriter writer(&buffer);
    writer.setResolution(72);
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));
    writer.setPageSize(makePageSize(stampedIndices->first()));
    writer.setCreator(QStringLiteral("Sheaf"));

    QPainter painter(&writer);
    if (!painter.isActive())
        return {};
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::LosslessImageRendering, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    for (int k = 0; k < stampedIndices->size(); ++k) {
        const int pageIdx = stampedIndices->at(k);
        if (k > 0) {
            writer.setPageSize(makePageSize(pageIdx));
            writer.newPage();
        }
        const QSizeF disp = geoms.at(pageIdx).displaySize();
        for (const PageStamp &st : pages.at(pageIdx).stamps) {
            const QRectF target(st.x * disp.width(), st.y * disp.height(),
                                st.w * disp.width(), st.h * disp.height());
            const QColor ink(st.colorHex.isEmpty() ? QStringLiteral("#111827") : st.colorHex);

            if (st.kind == QLatin1String("signature") && !st.resolvedImage.isNull()) {
                const QSizeF imgSz = st.resolvedImage.size();
                if (imgSz.width() > 0 && imgSz.height() > 0) {
                    const qreal scale = std::min(target.width() / imgSz.width(), target.height() / imgSz.height());
                    const qreal drawW = imgSz.width() * scale;
                    const qreal drawH = imgSz.height() * scale;
                    const QRectF fitted(target.center().x() - drawW * 0.5,
                                        target.center().y() - drawH * 0.5, drawW, drawH);
                    painter.drawImage(fitted, st.resolvedImage);
                }
            } else if (st.kind == QLatin1String("check")) {
                QPainterPath path;
                path.moveTo(target.left() + target.width() * 0.16, target.top() + target.height() * 0.54);
                path.lineTo(target.left() + target.width() * 0.42, target.top() + target.height() * 0.80);
                path.lineTo(target.left() + target.width() * 0.86, target.top() + target.height() * 0.22);
                const qreal strokeW = std::clamp(std::min(target.width(), target.height()) * 0.14, 1.4, 5.0);
                painter.setPen(QPen(ink, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(path);
            } else if (st.kind == QLatin1String("text") && !st.text.trimmed().isEmpty()) {
                QFont font(QStringLiteral("Sans Serif"));
                // At 72 DPI, pixelSize matches PDF points 1:1.
                font.setPixelSize(std::clamp(static_cast<int>(std::llround(st.fontSizePt)), 6, 96));
                // Disable OpenType ligatures (fi/fl/ffi) so stamped text stays literally
                // searchable and copyable across fonts like Noto Sans in QPdfWriter.
                font.setFeature(QFont::Tag("liga"), 0);
                font.setFeature(QFont::Tag("clig"), 0);
                painter.setFont(font);
                painter.setPen(ink);
                painter.drawText(target, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, st.text);
            }
        }
    }
    painter.end();
    buffer.close();
    return pdfBytes;
}

bool copyFileAtomically(const QString &srcPath, const QString &dstPath, QString *error) {
    QFile in(srcPath);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QString("Could not read temporary output: %1").arg(in.errorString());
        return false;
    }

    QSaveFile out(dstPath);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QString("Could not write %1: %2").arg(dstPath, out.errorString());
        return false;
    }

    QByteArray chunk(65536, Qt::Uninitialized);
    while (!in.atEnd()) {
        const qint64 n = in.read(chunk.data(), chunk.size());
        if (n < 0) {
            out.cancelWriting();
            if (error)
                *error = QString("Read error while saving: %1").arg(in.errorString());
            return false;
        }
        if (n > 0 && out.write(chunk.constData(), n) != n) {
            out.cancelWriting();
            if (error)
                *error = QString("Write error while saving %1: %2").arg(dstPath, out.errorString());
            return false;
        }
    }

    if (!out.commit()) {
        if (error)
            *error = QString("Could not save %1: %2").arg(dstPath, out.errorString());
        return false;
    }
    return true;
}

void flattenOutline(const QVector<Poppler::OutlineItem> &items, const QString &sourcePath,
                    int pageCount, int depth, QList<OutlineEntry> &out) {
    for (const Poppler::OutlineItem &item : items) {
        if (item.isNull())
            continue;
        const QString title = item.name().trimmed();
        if (!title.isEmpty()) {
            const auto dest = item.destination();
            const int pNum = dest ? dest->pageNumber() : 0;
            if (pNum >= 1 && pNum <= pageCount)
                out.append({title, sourcePath, pNum - 1, depth});
        }
        if (item.hasChildren() && depth < 6)
            flattenOutline(item.children(), sourcePath, pageCount, depth + 1, out);
    }
}

} // namespace

int normalizeRotation(int degrees) {
    const int modded = ((degrees % 360) + 360) % 360;
    return ((modded + 45) / 90 * 90) % 360;
}

QRectF rotateNormalizedRect(const QRectF &r, int clockwiseDegrees) {
    const QRectF n = r.normalized();
    switch (normalizeRotation(clockwiseDegrees)) {
    case 90:
        return QRectF(1.0 - n.bottom(), n.left(), n.height(), n.width());
    case 180:
        return QRectF(1.0 - n.right(), 1.0 - n.bottom(), n.width(), n.height());
    case 270:
        return QRectF(n.top(), 1.0 - n.right(), n.height(), n.width());
    default:
        return n;
    }
}

QRectF unrotateNormalizedRect(const QRectF &r, int clockwiseDegrees) {
    return rotateNormalizedRect(r, -clockwiseDegrees);
}

bool isPdfPath(const QString &path) {
    return QFileInfo(path).suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0;
}

bool isSupportedImagePath(const QString &path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QStringList suffixes = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("tif"), QStringLiteral("tiff")
    };
    return suffixes.contains(suffix);
}

bool isSupportedInputPath(const QString &path) {
    return isPdfPath(path) || isSupportedImagePath(path);
}

std::optional<SourceInfo> inspectFile(const QString &path, QString *error) {
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        if (error)
            *error = QString("Can't find %1.").arg(path);
        return std::nullopt;
    }

    const QString canonical = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    SourceInfo info;
    info.path = canonical;
    info.name = fi.fileName();
    info.fileSize = fi.size();

    if (isSupportedImagePath(canonical)) {
        QImageReader reader(canonical);
        reader.setAutoTransform(true);
        QSize px = reader.size();
        if (px.isEmpty()) {
            const QImage img = reader.read();
            if (img.isNull()) {
                if (error)
                    *error = QString("%1 isn't an image Sheaf can read.").arg(fi.fileName());
                return std::nullopt;
            }
            px = img.size();
        } else {
            const QImageIOHandler::Transformations t = reader.transformation();
            if (t == QImageIOHandler::TransformationRotate90
                || t == QImageIOHandler::TransformationRotate270
                || t == QImageIOHandler::TransformationFlipAndRotate90
                || t == QImageIOHandler::TransformationMirrorAndRotate90) {
                px.transpose();
            }
        }
        const QSizeF pts = imagePageSizePoints(px);
        info.isImage = true;
        PageSpec page;
        page.sourcePath = canonical;
        page.sourceName = info.name;
        page.isImage = true;
        page.sourcePage = 0;
        page.widthPt = pts.width();
        page.heightPt = pts.height();
        info.pages.append(page);
        return info;
    }

    // Try loading as PDF regardless of extension so extensionless PDF files work too.
    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(canonical);
    if (!doc) {
        if (error)
            *error = QString("%1 isn't a PDF or supported image Sheaf can read.").arg(fi.fileName());
        return std::nullopt;
    }
    if (doc->isLocked()) {
        if (error)
            *error = QString("%1 is password protected.").arg(fi.fileName());
        return std::nullopt;
    }
    const int count = doc->numPages();
    if (count <= 0) {
        if (error)
            *error = QString("%1 has no pages.").arg(fi.fileName());
        return std::nullopt;
    }

    info.isImage = false;
    info.pages.reserve(count);
    for (int i = 0; i < count; ++i) {
        std::unique_ptr<Poppler::Page> page = doc->page(i);
        const QSizeF pts = page ? page->pageSizeF() : QSizeF(TargetBoxShortPt, TargetBoxLongPt);
        PageSpec spec;
        spec.sourcePath = canonical;
        spec.sourceName = info.name;
        spec.isImage = false;
        spec.sourcePage = i;
        spec.widthPt = pts.width() > 0 ? pts.width() : TargetBoxShortPt;
        spec.heightPt = pts.height() > 0 ? pts.height() : TargetBoxLongPt;
        info.pages.append(spec);
    }
    flattenOutline(doc->outline(), canonical, count, 0, info.outline);
    return info;
}

QList<SearchHit> searchPages(const QList<PageSpec> &pages, const QString &query) {
    const QString needle = query.trimmed();
    if (needle.isEmpty() || pages.isEmpty())
        return {};

    QList<SearchHit> hits;
    std::map<QString, std::unique_ptr<Poppler::Document>> docs;
    for (int i = 0; i < pages.size(); ++i) {
        const PageSpec &spec = pages.at(i);
        if (spec.isImage)
            continue;
        auto it = docs.find(spec.sourcePath);
        if (it == docs.end()) {
            it = docs.emplace(spec.sourcePath, Poppler::Document::load(spec.sourcePath)).first;
        }
        Poppler::Document *doc = it->second.get();
        if (!doc || spec.sourcePage < 0 || spec.sourcePage >= doc->numPages())
            continue;
        std::unique_ptr<Poppler::Page> page = doc->page(spec.sourcePage);
        if (!page)
            continue;
        const QSizeF sizePt = page->pageSizeF();
        if (sizePt.width() <= 0.0 || sizePt.height() <= 0.0)
            continue;

        const QList<QRectF> boxes = page->search(needle, Poppler::Page::IgnoreCase);
        for (const QRectF &box : boxes) {
            const QRectF norm(
                std::clamp(box.x() / sizePt.width(), 0.0, 1.0),
                std::clamp(box.y() / sizePt.height(), 0.0, 1.0),
                std::clamp(box.width() / sizePt.width(), 0.0, 1.0),
                std::clamp(box.height() / sizePt.height(), 0.0, 1.0));
            hits.append({i, rotateNormalizedRect(norm, spec.extraRotation)});
        }
    }
    return hits;
}

QString extractPageText(const PageSpec &spec, const QRectF &displayNormRect) {
    if (spec.isImage)
        return {};
    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(spec.sourcePath);
    if (!doc || spec.sourcePage < 0 || spec.sourcePage >= doc->numPages())
        return {};
    std::unique_ptr<Poppler::Page> page = doc->page(spec.sourcePage);
    if (!page)
        return {};
    if (displayNormRect.isNull() || displayNormRect.width() <= 0.0 || displayNormRect.height() <= 0.0)
        return page->text(QRectF()).trimmed();

    const QSizeF sizePt = page->pageSizeF();
    const QRectF pdfNorm = unrotateNormalizedRect(displayNormRect, spec.extraRotation);
    const QRectF rectPt(
        std::clamp(pdfNorm.x(), 0.0, 1.0) * sizePt.width(),
        std::clamp(pdfNorm.y(), 0.0, 1.0) * sizePt.height(),
        std::clamp(pdfNorm.width(), 0.0, 1.0) * sizePt.width(),
        std::clamp(pdfNorm.height(), 0.0, 1.0) * sizePt.height());
    return page->text(rectPt).trimmed();
}

std::optional<QList<PageSelection>> parsePageRanges(const QString &spec, int pageCount, QString *error) {
    if (pageCount <= 0) {
        if (error)
            *error = QStringLiteral("Document has no pages.");
        return std::nullopt;
    }
    const QString trimmed = spec.trimmed();
    if (trimmed.isEmpty()) {
        if (error)
            *error = QStringLiteral("Specify at least one page (for example 1-3,5).");
        return std::nullopt;
    }

    static const QRegularExpression tokenRe(
        QStringLiteral("^([0-9]+|end)(?:-([0-9]+|end))?(?:r(-?[0-9]+))?$"),
        QRegularExpression::CaseInsensitiveOption);

    auto resolveIndex = [pageCount](const QString &tok, bool *ok) -> int {
        if (tok.compare(QStringLiteral("end"), Qt::CaseInsensitive) == 0) {
            *ok = true;
            return pageCount;
        }
        const int n = tok.toInt(ok);
        return n;
    };

    QList<PageSelection> result;
    const QStringList parts = trimmed.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &rawPart : parts) {
        const QString part = rawPart.trimmed();
        if (part.isEmpty())
            continue;
        const QRegularExpressionMatch m = tokenRe.match(part);
        if (!m.hasMatch()) {
            if (error)
                *error = QString("Invalid page specification: %1").arg(part);
            return std::nullopt;
        }
        bool okStart = false;
        const int start = resolveIndex(m.captured(1), &okStart);
        int end = start;
        if (!m.captured(2).isEmpty()) {
            bool okEnd = false;
            end = resolveIndex(m.captured(2), &okEnd);
            if (!okEnd) {
                if (error)
                    *error = QString("Invalid page range: %1").arg(part);
                return std::nullopt;
            }
        }
        if (!okStart || start < 1 || start > pageCount || end < 1 || end > pageCount) {
            if (error)
                *error = QString("Page range %1 is out of bounds (1–%2).").arg(part).arg(pageCount);
            return std::nullopt;
        }

        int rot = 0;
        if (!m.captured(3).isEmpty()) {
            bool okRot = false;
            const int deg = m.captured(3).toInt(&okRot);
            if (!okRot || deg % 90 != 0) {
                if (error)
                    *error = QString("Rotation must be a multiple of 90 degrees: %1").arg(part);
                return std::nullopt;
            }
            rot = normalizeRotation(deg);
        }

        const int step = start <= end ? 1 : -1;
        for (int p = start;; p += step) {
            result.append({p - 1, rot});
            if (p == end)
                break;
        }
    }

    if (result.isEmpty()) {
        if (error)
            *error = QStringLiteral("No pages matched the specification.");
        return std::nullopt;
    }
    return result;
}

std::optional<QList<QList<int>>> parseSplitRanges(const QString &spec, int pageCount, QString *error) {
    const QString trimmed = spec.trimmed();
    if (trimmed.isEmpty()) {
        if (error)
            *error = QStringLiteral("Enter one or more page ranges (for example 1-3, 4-6).");
        return std::nullopt;
    }
    const QChar sep = trimmed.contains(QLatin1Char(';')) ? QLatin1Char(';') : QLatin1Char(',');
    const QStringList tokens = trimmed.split(sep, Qt::SkipEmptyParts);
    QList<QList<int>> groups;
    for (const QString &tok : tokens) {
        auto parsed = parsePageRanges(tok, pageCount, error);
        if (!parsed)
            return std::nullopt;
        QList<int> indices;
        indices.reserve(parsed->size());
        for (const PageSelection &sel : *parsed)
            indices.append(sel.pageIndex);
        groups.append(std::move(indices));
    }
    if (groups.isEmpty()) {
        if (error)
            *error = QStringLiteral("Enter one or more page ranges.");
        return std::nullopt;
    }
    return groups;
}

bool writePdf(const QList<PageSpec> &pages, const QString &outputPath, QString *error) {
    if (pages.isEmpty()) {
        if (error)
            *error = QStringLiteral("Cannot save an empty document.");
        return false;
    }

    const QFileInfo outInfo(outputPath);
    if (!QDir().mkpath(outInfo.absolutePath())) {
        if (error)
            *error = QString("Could not create destination folder %1.").arg(outInfo.absolutePath());
        return false;
    }

    try {
        QPDF outDoc;
        outDoc.emptyPDF();
        QPDFPageDocumentHelper outPages(outDoc);

        // Keep every source QPDF and in-memory image PDF buffer alive until
        // QPDFWriter::write() completes.
        std::map<QString, std::unique_ptr<QPDF>> pdfSources;
        std::map<QString, std::vector<QPDFPageObjectHelper>> pdfSourcePages;
        std::map<QString, QByteArray> imageBuffers;
        std::map<QString, std::unique_ptr<QPDF>> imageSources;

        for (const PageSpec &spec : pages) {
            QPDFPageObjectHelper sourcePage(QPDFObjectHandle::newNull());
            if (spec.isImage) {
                auto it = imageSources.find(spec.sourcePath);
                if (it == imageSources.end()) {
                    QString imgErr;
                    QByteArray pdfBytes = imageToSinglePagePdf(spec.sourcePath, spec.widthPt, spec.heightPt, &imgErr);
                    if (pdfBytes.isEmpty()) {
                        if (error)
                            *error = imgErr;
                        return false;
                    }
                    auto bufIt = imageBuffers.emplace(spec.sourcePath, std::move(pdfBytes)).first;
                    auto qpdf = std::make_unique<QPDF>();
                    qpdf->processMemoryFile(
                        spec.sourceName.toUtf8().constData(),
                        bufIt->second.constData(),
                        static_cast<size_t>(bufIt->second.size()));
                    it = imageSources.emplace(spec.sourcePath, std::move(qpdf)).first;
                }
                QPDFPageDocumentHelper imgPages(*it->second);
                auto all = imgPages.getAllPages();
                if (all.empty()) {
                    if (error)
                        *error = QString("Failed to convert image %1 to a PDF page.").arg(spec.sourceName);
                    return false;
                }
                sourcePage = all[0];
            } else {
                auto it = pdfSources.find(spec.sourcePath);
                if (it == pdfSources.end()) {
                    auto qpdf = std::make_unique<QPDF>();
                    qpdf->processFile(spec.sourcePath.toUtf8().constData());
                    QPDFPageDocumentHelper helper(*qpdf);
                    helper.pushInheritedAttributesToPage();
                    auto all = helper.getAllPages();
                    pdfSourcePages.emplace(spec.sourcePath, std::move(all));
                    it = pdfSources.emplace(spec.sourcePath, std::move(qpdf)).first;
                }
                auto &all = pdfSourcePages.at(spec.sourcePath);
                if (spec.sourcePage < 0 || static_cast<size_t>(spec.sourcePage) >= all.size()) {
                    if (error)
                        *error = QString("Page %1 is missing from %2.").arg(spec.sourcePage + 1).arg(spec.sourceName);
                    return false;
                }
                sourcePage = all[static_cast<size_t>(spec.sourcePage)];
            }

            // Shallow-copying the page dictionary ensures duplicated pages can
            // hold independent rotations without mutating each other.
            QPDFPageObjectHelper copy = sourcePage.shallowCopyPage();
            outPages.addPage(copy, false);
            auto destPages = outPages.getAllPages();
            QPDFPageObjectHelper &added = destPages.back();
            const int rot = normalizeRotation(spec.extraRotation);
            if (rot != 0)
                added.rotatePage(rot, true);
        }

        // Prune resources from unreferenced pages when extracting subsets.
        auto destPages = outPages.getAllPages();
        for (auto &page : destPages)
            page.removeUnreferencedResources();

        // Stamp signatures, text, dates, and checkmarks as crisp PDF Form XObjects
        // without rasterizing or degrading the underlying vector PDF content.
        QList<PageGeometry> geoms;
        geoms.reserve(static_cast<int>(destPages.size()));
        for (auto &page : destPages)
            geoms.append(readPageGeometry(page));

        QList<int> stampedIndices;
        const QByteArray overlayBytes = renderStampOverlayPdf(pages, geoms, &stampedIndices);
        QPDF overlayDoc;
        if (!overlayBytes.isEmpty() && !stampedIndices.isEmpty()) {
            overlayDoc.processMemoryFile("sheaf-overlay.pdf", overlayBytes.constData(),
                                         static_cast<size_t>(overlayBytes.size()));
            auto overlayPages = QPDFPageDocumentHelper(overlayDoc).getAllPages();
            for (int k = 0; k < stampedIndices.size() && static_cast<size_t>(k) < overlayPages.size(); ++k) {
                const int pageIdx = stampedIndices.at(k);
                QPDFPageObjectHelper &destPage = destPages.at(static_cast<size_t>(pageIdx));
                QPDFPageObjectHelper &ovPage = overlayPages.at(static_cast<size_t>(k));
                const auto ovBox = boxRect(ovPage.getMediaBox());
                const double ovHeight = ovBox.ury - ovBox.lly;

                QPDFObjectHandle form = outDoc.copyForeignObject(ovPage.getFormXObjectForPage(false));
                QPDFObjectHandle pageObj = destPage.getObjectHandle();
                QPDFObjectHandle resources = pageObj.getKey("/Resources");
                resources = resources.isDictionary() ? resources.shallowCopy() : QPDFObjectHandle::newDictionary();
                QPDFObjectHandle xobjects = resources.getKey("/XObject");
                xobjects = xobjects.isDictionary() ? xobjects.shallowCopy() : QPDFObjectHandle::newDictionary();
                int suffix = 0;
                const std::string resName = resources.getUniqueResourceName("/SheafFx", suffix);
                xobjects.replaceKey(resName, form);
                resources.replaceKey("/XObject", xobjects);
                pageObj.replaceKey("/Resources", resources);

                destPage.addPageContents(QPDFObjectHandle::newStream(&outDoc, "q\n"), true);
                const QString cmd = QStringLiteral("\nQ\nq %1 cm %2 Do Q\n")
                                        .arg(overlayMatrix(geoms.at(pageIdx), ovHeight),
                                             QString::fromStdString(resName));
                destPage.addPageContents(QPDFObjectHandle::newStream(&outDoc, cmd.toStdString()), false);
            }
        }

        QSaveFile saveFile(outputPath);
        saveFile.setDirectWriteFallback(false);
        if (!saveFile.open(QIODevice::WriteOnly)) {
            if (error)
                *error = QString("Could not write %1: %2").arg(outputPath, saveFile.errorString());
            return false;
        }

        SaveFilePipeline pipeline(saveFile);
        QPDFWriter writer(outDoc);
        writer.setOutputPipeline(&pipeline);
        writer.setCompressStreams(true);
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.write();

        if (!saveFile.commit()) {
            if (error)
                *error = QString("Could not save %1: %2").arg(outputPath, saveFile.errorString());
            return false;
        }
        return true;
    } catch (const std::exception &ex) {
        if (error)
            *error = QString::fromUtf8(ex.what());
        return false;
    }
}

bool isValidPreset(const QString &preset) {
    return preset == QLatin1String("screen") || preset == QLatin1String("ebook") || preset == QLatin1String("printer");
}

QStringList ghostscriptArgs(const QString &preset, const QString &inputPath, const QString &outputPath) {
    return {
        QStringLiteral("-sDEVICE=pdfwrite"),
        QStringLiteral("-dCompatibilityLevel=1.4"),
        QStringLiteral("-dPDFSETTINGS=/") + preset,
        QStringLiteral("-dNOPAUSE"),
        QStringLiteral("-dQUIET"),
        QStringLiteral("-dBATCH"),
        QStringLiteral("-dSAFER"),
        QStringLiteral("-sOutputFile=") + outputPath,
        inputPath,
    };
}

std::optional<CompressResult> compressPdfFile(const QString &inputPath, const QString &outputPath,
                                              const QString &preset, QString *error) {
    if (!isValidPreset(preset)) {
        if (error)
            *error = QString("Unknown compression preset: %1 (use screen, ebook, or printer).").arg(preset);
        return std::nullopt;
    }

    const QString gs = QStandardPaths::findExecutable(QStringLiteral("gs"));
    if (gs.isEmpty()) {
        if (error)
            *error = QStringLiteral("Ghostscript (gs) is not installed.");
        return std::nullopt;
    }

    const QFileInfo inInfo(inputPath);
    if (!inInfo.isFile()) {
        if (error)
            *error = QString("Can't find %1.").arg(inputPath);
        return std::nullopt;
    }

    const QFileInfo outInfo(outputPath);
    if (!QDir().mkpath(outInfo.absolutePath())) {
        if (error)
            *error = QString("Could not create destination folder %1.").arg(outInfo.absolutePath());
        return std::nullopt;
    }

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        if (error)
            *error = QStringLiteral("Could not create temporary directory for compression.");
        return std::nullopt;
    }

    const QString gsOut = tempDir.filePath(QStringLiteral("compressed.pdf"));
    QProcess proc;
    proc.start(gs, ghostscriptArgs(preset, inputPath, gsOut));
    if (!proc.waitForStarted(10000)) {
        if (error)
            *error = QStringLiteral("Could not start Ghostscript.");
        return std::nullopt;
    }
    if (!proc.waitForFinished(-1) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        const QString errOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        if (error)
            *error = errOut.isEmpty() ? QStringLiteral("Ghostscript failed to compress the PDF.") : errOut;
        return std::nullopt;
    }

    if (!copyFileAtomically(gsOut, outputPath, error))
        return std::nullopt;

    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(outputPath);
    CompressResult res;
    res.beforeBytes = inInfo.size();
    res.afterBytes = QFileInfo(outputPath).size();
    res.pages = doc ? doc->numPages() : 0;
    return res;
}

std::optional<CompressResult> writeAndCompressPdf(const QList<PageSpec> &pages, const QString &outputPath,
                                                  const QString &preset, QString *error) {
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        if (error)
            *error = QStringLiteral("Could not create temporary directory.");
        return std::nullopt;
    }
    const QString staged = tempDir.filePath(QStringLiteral("staged.pdf"));
    if (!writePdf(pages, staged, error))
        return std::nullopt;
    return compressPdfFile(staged, outputPath, preset, error);
}

QImage renderPageImage(const QString &sourcePath, bool isImage, int sourcePage, int widthPx, int extraRotation) {
    const int targetW = std::clamp(widthPx, 16, MaxRenderWidth);
    QImage image;
    if (isImage) {
        QImageReader reader(sourcePath);
        reader.setAutoTransform(true);
        const QSize sz = reader.size();
        if (!sz.isEmpty() && sz.width() > targetW) {
            const int targetH = std::max(1, static_cast<int>(std::llround(double(sz.height()) * targetW / sz.width())));
            reader.setScaledSize(QSize(targetW, targetH));
        }
        image = reader.read();
    } else {
        // Fresh Poppler::Document per render avoids Poppler 26.x hangs/aborts
        // when rendering multiple pages from one document instance.
        std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(sourcePath);
        if (!doc || sourcePage < 0 || sourcePage >= doc->numPages())
            return {};
        doc->setRenderHint(Poppler::Document::Antialiasing);
        doc->setRenderHint(Poppler::Document::TextAntialiasing);
        std::unique_ptr<Poppler::Page> page = doc->page(sourcePage);
        if (!page)
            return {};
        const qreal points = page->pageSizeF().width();
        if (points <= 0.0)
            return {};
        const qreal dpi = 72.0 * targetW / points;
        image = page->renderToImage(dpi, dpi);
    }

    const int rot = normalizeRotation(extraRotation);
    if (!image.isNull() && rot != 0)
        image = image.transformed(QTransform().rotate(rot), Qt::SmoothTransformation);
    return image;
}

QString formatBytesEn(qint64 bytes) {
    if (bytes < 1024)
        return QString("%1 B").arg(bytes);
    const double kb = bytes / 1024.0;
    if (kb < 1024.0)
        return QString("%1 KB").arg(kb, 0, 'f', kb < 10.0 ? 1 : 0);
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return QString("%1 MB").arg(mb, 0, 'f', mb < 10.0 ? 2 : 1);
    return QString("%1 GB").arg(mb / 1024.0, 0, 'f', 2);
}

} // namespace pdfops
