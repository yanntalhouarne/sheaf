#include "signatures.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

SignatureLibrary::SignatureLibrary(const QString &directory, bool scanSigned, QObject *parent)
    : QObject(parent),
      m_dir(directory.isEmpty()
                ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/signatures")
                : directory),
      m_scanSigned(scanSigned) {
    reload();
}

QVariantList SignatureLibrary::signatures() const {
    QVariantList out;
    out.reserve(m_items.size());
    for (const auto &item : m_items) {
        out.append(QVariantMap{
            {QStringLiteral("name"), item.name},
            {QStringLiteral("path"), item.path},
            {QStringLiteral("readOnly"), item.readOnly},
            {QStringLiteral("aspect"), item.aspect},
        });
    }
    return out;
}

QString SignatureLibrary::firstSignatureName() const {
    return m_items.isEmpty() ? QString() : m_items.first().name;
}

QImage SignatureLibrary::image(const QString &name) const {
    for (const auto &item : m_items) {
        if (item.name == name) {
            QImage img(item.path);
            return img;
        }
    }
    return {};
}

qreal SignatureLibrary::aspect(const QString &name) const {
    for (const auto &item : m_items) {
        if (item.name == name)
            return item.aspect;
    }
    return 2.8;
}

QString SignatureLibrary::sanitizeName(const QString &name) {
    QString clean = name.trimmed();
    clean.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]+")), QStringLiteral("-"));
    clean = clean.left(48).trimmed();
    return clean.isEmpty() ? QStringLiteral("Signature") : clean;
}

QImage SignatureLibrary::extractInkFromPaper(const QImage &source, qreal threshold) {
    if (source.isNull())
        return {};
    QImage argb = source.convertToFormat(QImage::Format_ARGB32);

    // If the input already has substantial transparency (a clean PNG signature),
    // preserve its existing alpha channel rather than thresholding it away.
    int transparentPixels = 0;
    const int total = argb.width() * argb.height();
    for (int y = 0; y < argb.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(row[x]) < 240)
                ++transparentPixels;
        }
    }
    if (total > 0 && transparentPixels > total / 10)
        return cropToInk(argb);

    // Estimate paper brightness from the outer border pixels so tinted/warm scans work too.
    double borderLumaSum = 0.0;
    int borderCount = 0;
    auto luma = [](QRgb px) -> double {
        return (0.299 * qRed(px) + 0.587 * qGreen(px) + 0.114 * qBlue(px)) / 255.0;
    };
    for (int x = 0; x < argb.width(); ++x) {
        borderLumaSum += luma(argb.pixel(x, 0)) + luma(argb.pixel(x, argb.height() - 1));
        borderCount += 2;
    }
    for (int y = 1; y < argb.height() - 1; ++y) {
        borderLumaSum += luma(argb.pixel(0, y)) + luma(argb.pixel(argb.width() - 1, y));
        borderCount += 2;
    }
    const double paperLuma = borderCount > 0 ? std::max(0.55, borderLumaSum / borderCount) : 0.95;
    const double thr = std::clamp(static_cast<double>(threshold), 0.05, 0.70);

    for (int y = 0; y < argb.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(argb.scanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            const QRgb px = row[x];
            const double darkness = std::max(0.0, paperLuma - luma(px));
            if (darkness < thr * 0.45) {
                row[x] = qRgba(0, 0, 0, 0);
            } else {
                const double alphaNorm = std::clamp((darkness - thr * 0.45) / std::max(0.05, thr * 0.85), 0.0, 1.0);
                const int alpha = static_cast<int>(std::llround(alphaNorm * 255.0));
                row[x] = qRgba(qRed(px), qGreen(px), qBlue(px), alpha);
            }
        }
    }
    return cropToInk(argb);
}

QImage SignatureLibrary::cropToInk(const QImage &image, int padding) {
    if (image.isNull())
        return {};
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    int minX = argb.width(), minY = argb.height(), maxX = -1, maxY = -1;
    for (int y = 0; y < argb.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(row[x]) > 12) {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return {};

    const QRect box(minX, minY, maxX - minX + 1, maxY - minY + 1);
    const QImage cropped = argb.copy(box);
    QImage padded(cropped.width() + padding * 2, cropped.height() + padding * 2, QImage::Format_ARGB32);
    padded.fill(Qt::transparent);
    QPainter p(&padded);
    p.drawImage(padding, padding, cropped);
    p.end();
    return padded;
}

bool SignatureLibrary::saveImage(const QString &name, const QImage &image, QString *error) {
    const QImage cropped = cropToInk(image);
    if (cropped.isNull()) {
        if (error)
            *error = QStringLiteral("Draw or select a non-empty signature first.");
        return false;
    }
    if (!QDir().mkpath(m_dir)) {
        if (error)
            *error = QString("Could not create signature folder %1.").arg(m_dir);
        return false;
    }
    const QString clean = sanitizeName(name);
    const QString outPath = QDir(m_dir).filePath(clean + QStringLiteral(".png"));

    QByteArray pngBytes;
    QBuffer buf(&pngBytes);
    if (!buf.open(QIODevice::WriteOnly) || !cropped.save(&buf, "PNG")) {
        if (error)
            *error = QStringLiteral("Could not encode signature PNG.");
        return false;
    }

    QSaveFile file(outPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(pngBytes) != pngBytes.size() || !file.commit()) {
        if (error)
            *error = QString("Could not save signature %1: %2").arg(clean, file.errorString());
        return false;
    }
    reload();
    return true;
}

bool SignatureLibrary::importFromFile(const QString &name, const QString &imagePath, qreal threshold, QString *error) {
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    const QImage raw = reader.read();
    if (raw.isNull()) {
        if (error)
            *error = QString("Could not read signature image %1.").arg(QFileInfo(imagePath).fileName());
        return false;
    }
    const QImage ink = extractInkFromPaper(raw, threshold);
    if (ink.isNull()) {
        if (error)
            *error = QStringLiteral("No ink detected in that image.");
        return false;
    }
    return saveImage(name.trimmed().isEmpty() ? QFileInfo(imagePath).completeBaseName() : name, ink, error);
}

bool SignatureLibrary::createTyped(const QString &name, const QString &text, const QColor &ink, QString *error) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        if (error)
            *error = QStringLiteral("Type a signature first.");
        return false;
    }

    QFont font(QStringLiteral("Serif"));
    font.setPixelSize(96);
    font.setItalic(true);
    font.setWeight(QFont::Normal);
    const QFontMetricsF fm(font);
    const QRectF bounds = fm.tightBoundingRect(trimmed);
    const int w = std::max(120, static_cast<int>(std::ceil(bounds.width())) + 64);
    const int h = std::max(80, static_cast<int>(std::ceil(bounds.height())) + 64);

    QImage canvas(w, h, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setFont(font);
    p.setPen(ink.isValid() ? ink : QColor(QStringLiteral("#111827")));
    p.drawText(QPointF(32.0 - bounds.left(), 32.0 - bounds.top()), trimmed);
    p.end();

    return saveImage(name.trimmed().isEmpty() ? trimmed : name, canvas, error);
}

bool SignatureLibrary::removeSignature(const QString &name) {
    for (const auto &item : m_items) {
        if (item.name == name && !item.readOnly) {
            if (QFile::remove(item.path)) {
                reload();
                return true;
            }
            return false;
        }
    }
    return false;
}

void SignatureLibrary::reload() {
    QList<SavedSignature> next;
    QSet<QString> seenNames;

    auto scanDir = [&](const QString &dirPath, bool readOnly) {
        const QDir dir(dirPath);
        if (!dir.exists())
            return;
        for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.png")}, QDir::Files, QDir::Name)) {
            const QString name = fi.completeBaseName();
            if (name.isEmpty() || seenNames.contains(name))
                continue;
            QImageReader reader(fi.absoluteFilePath());
            const QSize sz = reader.size();
            const qreal asp = (!sz.isEmpty() && sz.height() > 0)
                                  ? std::clamp(double(sz.width()) / sz.height(), 0.5, 8.0)
                                  : 2.8;
            seenNames.insert(name);
            next.append({name, fi.absoluteFilePath(), readOnly, asp});
        }
    };

    scanDir(m_dir, false);
    if (m_scanSigned) {
        // Also surface signatures already saved by Omarchy's Signed app.
        const QString signedDir = QDir::homePath() + QStringLiteral("/.local/share/signed");
        scanDir(signedDir, true);
        scanDir(signedDir + QStringLiteral("/signatures"), true);
    }

    m_items = std::move(next);
    ++m_revision;
    emit changed();
}

// ---- SignatureImageProvider ------------------------------------------------

SignatureImageProvider::SignatureImageProvider(const SignatureLibrary *library)
    : QQuickImageProvider(QQuickImageProvider::Image), m_library(library) {}

QImage SignatureImageProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    if (!m_library)
        return {};
    // Strip optional "?v=N" cache-busting query suffix.
    const int q = id.indexOf(QLatin1Char('?'));
    const QString name = QUrl::fromPercentEncoding((q >= 0 ? id.left(q) : id).toUtf8());
    const QImage img = m_library->image(name);
    if (size)
        *size = img.size();
    return img;
}

// ---- SignaturePad ----------------------------------------------------------

SignaturePad::SignaturePad(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

void SignaturePad::setInkColor(const QColor &color) {
    if (m_inkColor == color)
        return;
    m_inkColor = color;
    emit inkColorChanged();
    update();
}

void SignaturePad::clear() {
    if (m_strokes.isEmpty())
        return;
    m_strokes.clear();
    emit emptyChanged();
    update();
}

void SignaturePad::beginStroke(qreal x, qreal y) {
    const bool wasEmpty = m_strokes.isEmpty();
    m_strokes.append({QPointF(x, y)});
    if (wasEmpty)
        emit emptyChanged();
    update();
}

void SignaturePad::addPoint(qreal x, qreal y) {
    if (m_strokes.isEmpty()) {
        beginStroke(x, y);
        return;
    }
    auto &stroke = m_strokes.last();
    if (!stroke.isEmpty()) {
        const QPointF delta = QPointF(x, y) - stroke.constLast();
        if (delta.x() * delta.x() + delta.y() * delta.y() < 2.25)
            return;
    }
    stroke.append(QPointF(x, y));
    update();
}

void SignaturePad::endStroke() {
    update();
}

QImage SignaturePad::renderImage() const {
    if (m_strokes.isEmpty())
        return {};
    const int scale = 2; // 2x crisp oversampling for sharp PDF stamping.
    const int w = std::max(200, static_cast<int>(std::ceil(width())) * scale);
    const int h = std::max(100, static_cast<int>(std::ceil(height())) * scale);
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(Qt::transparent);

    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(scale, scale);

    QPen pen(m_inkColor, 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    for (const auto &stroke : m_strokes) {
        if (stroke.isEmpty())
            continue;
        if (stroke.size() == 1) {
            painter.drawPoint(stroke.first());
            continue;
        }
        QPainterPath path;
        path.moveTo(stroke.first());
        for (int i = 1; i < stroke.size() - 1; ++i) {
            const QPointF mid = (stroke[i] + stroke[i + 1]) * 0.5;
            path.quadTo(stroke[i], mid);
        }
        path.lineTo(stroke.last());
        painter.drawPath(path);
    }
    painter.end();
    return SignatureLibrary::cropToInk(img);
}

void SignaturePad::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing, true);
    QPen pen(m_inkColor, 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);

    for (const auto &stroke : m_strokes) {
        if (stroke.isEmpty())
            continue;
        if (stroke.size() == 1) {
            painter->drawPoint(stroke.first());
            continue;
        }
        QPainterPath path;
        path.moveTo(stroke.first());
        for (int i = 1; i < stroke.size() - 1; ++i) {
            const QPointF mid = (stroke[i] + stroke[i + 1]) * 0.5;
            path.quadTo(stroke[i], mid);
        }
        path.lineTo(stroke.last());
        painter->drawPath(path);
    }
}
