#pragma once

#include <QImage>
#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <optional>

namespace pdfops {

struct PageSpec {
    int id = 0;
    int sourceId = 0;
    QString sourcePath;
    QString sourceName;
    bool isImage = false;
    int sourcePage = 0;     // 0-based index within sourcePath (0 for images)
    int extraRotation = 0;  // Additional clockwise degrees: 0, 90, 180, or 270
    qreal widthPt = 612.0;  // Unrotated display width in PDF points
    qreal heightPt = 792.0; // Unrotated display height in PDF points

    // Content equivalence ignores transient UI ids so undoing back to the
    // last-saved arrangement cleanly clears the unsaved state.
    bool sameContent(const PageSpec &other) const {
        return sourcePath == other.sourcePath && isImage == other.isImage
               && sourcePage == other.sourcePage && extraRotation == other.extraRotation;
    }
};

struct OutlineEntry {
    QString title;
    QString sourcePath;
    int sourcePage = 0; // 0-based page index inside sourcePath
    int depth = 0;
};

struct SearchHit {
    int pageIndex = 0; // 0-based index into the current workspace pages
    QRectF rect;       // Normalized [0..1] display box accounting for extraRotation
};

struct SourceInfo {
    QString path;
    QString name;
    bool isImage = false;
    qint64 fileSize = 0;
    QList<PageSpec> pages;
    QList<OutlineEntry> outline;
};

struct PageSelection {
    int pageIndex = 0;      // 0-based index
    int extraRotation = 0;  // 0, 90, 180, or 270
};

struct CompressResult {
    qint64 beforeBytes = 0;
    qint64 afterBytes = 0;
    int pages = 0;
};

int normalizeRotation(int degrees);
bool isPdfPath(const QString &path);
bool isSupportedImagePath(const QString &path);
bool isSupportedInputPath(const QString &path);

// Map a normalized [0..1] rectangle between unrotated PDF space and displayed
// (extraRotation clockwise) space.
QRectF rotateNormalizedRect(const QRectF &r, int clockwiseDegrees);
QRectF unrotateNormalizedRect(const QRectF &r, int clockwiseDegrees);

// Inspect a PDF or image file and return its page descriptors and outline.
std::optional<SourceInfo> inspectFile(const QString &path, QString *error = nullptr);

// Search across an ordered list of workspace pages (case-insensitive).
QList<SearchHit> searchPages(const QList<PageSpec> &pages, const QString &query);

// Extract text from a single page, optionally limited to a normalized [0..1]
// rectangle in displayed (rotated) coordinates.
QString extractPageText(const PageSpec &page, const QRectF &displayNormRect = {});

// Parse a 1-based page expression like "1,3-5,2r90,7-4" into 0-based selections.
std::optional<QList<PageSelection>> parsePageRanges(const QString &spec, int pageCount, QString *error = nullptr);

// Parse range groups for splitting, e.g. "1-3, 4-6, 7" or "1-3; 4-6", into groups of 0-based page indices.
std::optional<QList<QList<int>>> parseSplitRanges(const QString &spec, int pageCount, QString *error = nullptr);

// Assemble pages (PDF and/or image sources) and write atomically via QSaveFile.
bool writePdf(const QList<PageSpec> &pages, const QString &outputPath, QString *error = nullptr);

// Validate preset name ("screen", "ebook", "printer") and build Ghostscript arguments.
bool isValidPreset(const QString &preset);
QStringList ghostscriptArgs(const QString &preset, const QString &inputPath, const QString &outputPath);

// Compress an existing PDF via Ghostscript and commit atomically via QSaveFile.
std::optional<CompressResult> compressPdfFile(const QString &inputPath, const QString &outputPath,
                                              const QString &preset, QString *error = nullptr);

// Assemble a page list and compress it in one step (never mutates originals).
std::optional<CompressResult> writeAndCompressPdf(const QList<PageSpec> &pages, const QString &outputPath,
                                                  const QString &preset, QString *error = nullptr);

// Render a single PDF page or image to a QImage at the requested pixel width.
QImage renderPageImage(const QString &sourcePath, bool isImage, int sourcePage, int widthPx, int extraRotation = 0);

// Human-readable byte size in English (for CLI output).
QString formatBytesEn(qint64 bytes);

} // namespace pdfops
