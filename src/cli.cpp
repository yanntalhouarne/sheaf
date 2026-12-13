#include "cli.h"

#include <QCommandLineParser>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "pdfops.h"
#include "signatures.h"

namespace {

void printLine(FILE *stream, const QString &text) {
    fprintf(stream, "%s\n", qPrintable(text));
}

void printJson(const QJsonObject &obj) {
    fputs(QJsonDocument(obj).toJson().constData(), stdout);
}

int fail(const QString &message) {
    printLine(stderr, message);
    return 1;
}

struct CliCmd {
    QCommandLineParser parser;

    CliCmd(const QString &name, const QString &description) {
        parser.setApplicationDescription(description);
        parser.addHelpOption();
        parser.addPositionalArgument(name, description, name);
    }

    void addJsonOption() {
        parser.addOption({QStringLiteral("json"), QStringLiteral("Print the result as JSON")});
    }

    bool isJson() const { return parser.isSet(QStringLiteral("json")); }
};

int cmdInfo(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("info"), QStringLiteral("Inspect a PDF or image: page count, file size, and page dimensions."));
    cmd.parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("PDF or image to inspect"), QStringLiteral("<file>"));
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString path = cmd.parser.positionalArguments().value(1);
    if (path.isEmpty())
        return fail(QStringLiteral("Name a PDF or image: sheaf info <file>"));

    QString err;
    auto info = pdfops::inspectFile(path, &err);
    if (!info)
        return fail(err);

    QJsonArray pagesJson;
    for (int i = 0; i < info->pages.size(); ++i) {
        const auto &p = info->pages.at(i);
        pagesJson.append(QJsonObject{
            {QStringLiteral("page"), i + 1},
            {QStringLiteral("widthPt"), std::round(p.widthPt * 10.0) / 10.0},
            {QStringLiteral("heightPt"), std::round(p.heightPt * 10.0) / 10.0},
            {QStringLiteral("orientation"), p.widthPt > p.heightPt ? QStringLiteral("landscape") : QStringLiteral("portrait")},
        });
    }

    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("path"), info->path},
            {QStringLiteral("name"), info->name},
            {QStringLiteral("isImage"), info->isImage},
            {QStringLiteral("bytes"), info->fileSize},
            {QStringLiteral("pageCount"), static_cast<int>(info->pages.size())},
            {QStringLiteral("pages"), pagesJson},
        });
        return 0;
    }

    printLine(stdout, QString("%1  (%2 pages, %3)")
                          .arg(info->name)
                          .arg(info->pages.size())
                          .arg(pdfops::formatBytesEn(info->fileSize)));
    for (int i = 0; i < info->pages.size(); ++i) {
        const auto &p = info->pages.at(i);
        printLine(stdout, QString("  %1  %2×%3 pt  (%4×%5 mm)")
                              .arg(i + 1, 3)
                              .arg(p.widthPt, 0, 'f', 1)
                              .arg(p.heightPt, 0, 'f', 1)
                              .arg(p.widthPt * 25.4 / 72.0, 0, 'f', 0)
                              .arg(p.heightPt * 25.4 / 72.0, 0, 'f', 0));
    }
    return 0;
}

int cmdMerge(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("merge"), QStringLiteral("Merge PDFs and/or images into a single PDF."));
    cmd.parser.addPositionalArgument(QStringLiteral("inputs"), QStringLiteral("Input PDFs or images"), QStringLiteral("<input1> <input2>..."));
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output PDF path"), QStringLiteral("path")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QStringList inputs = cmd.parser.positionalArguments().mid(1);
    const QString output = cmd.parser.value(QStringLiteral("output"));
    if (inputs.isEmpty())
        return fail(QStringLiteral("Specify at least one input PDF or image."));
    if (output.isEmpty())
        return fail(QStringLiteral("Specify an output file with -o <output.pdf>."));

    QList<pdfops::PageSpec> pages;
    for (const QString &inPath : inputs) {
        QString err;
        auto info = pdfops::inspectFile(inPath, &err);
        if (!info)
            return fail(err);
        pages.append(info->pages);
    }

    QString err;
    if (!pdfops::writePdf(pages, output, &err))
        return fail(err);

    const qint64 bytes = QFileInfo(output).size();
    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("output"), QFileInfo(output).absoluteFilePath()},
            {QStringLiteral("inputs"), static_cast<int>(inputs.size())},
            {QStringLiteral("pages"), static_cast<int>(pages.size())},
            {QStringLiteral("bytes"), bytes},
        });
    } else {
        printLine(stdout, QString("Merged %1 pages from %2 files into %3 (%4)")
                              .arg(pages.size())
                              .arg(inputs.size())
                              .arg(output, pdfops::formatBytesEn(bytes)));
    }
    return 0;
}

int cmdExtract(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("extract"),
               QStringLiteral("Extract, reorder, or rotate pages from a PDF (e.g. --pages 1,3-5,2r90)."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("p"), QStringLiteral("pages")},
                          QStringLiteral("1-based page expression (e.g. 1,3-5,2r90,end-1)"),
                          QStringLiteral("spec")});
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output PDF path"), QStringLiteral("path")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString spec = cmd.parser.value(QStringLiteral("pages"));
    const QString output = cmd.parser.value(QStringLiteral("output"));
    if (input.isEmpty() || spec.isEmpty() || output.isEmpty())
        return fail(QStringLiteral("Usage: sheaf extract <pdf> --pages <spec> -o <output.pdf>"));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    auto selections = pdfops::parsePageRanges(spec, info->pages.size(), &err);
    if (!selections)
        return fail(err);

    QList<pdfops::PageSpec> outPages;
    outPages.reserve(selections->size());
    for (const auto &sel : *selections) {
        pdfops::PageSpec p = info->pages.at(sel.pageIndex);
        p.extraRotation = sel.extraRotation;
        outPages.append(p);
    }

    if (!pdfops::writePdf(outPages, output, &err))
        return fail(err);

    const qint64 bytes = QFileInfo(output).size();
    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("output"), QFileInfo(output).absoluteFilePath()},
            {QStringLiteral("pages"), static_cast<int>(outPages.size())},
            {QStringLiteral("bytes"), bytes},
        });
    } else {
        printLine(stdout, QString("Extracted %1 pages to %2 (%3)")
                              .arg(outPages.size())
                              .arg(output, pdfops::formatBytesEn(bytes)));
    }
    return 0;
}

int cmdRotate(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("rotate"), QStringLiteral("Rotate all or selected pages of a PDF."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("d"), QStringLiteral("degrees")},
                          QStringLiteral("Clockwise rotation in degrees (90, 180, 270, or -90)"),
                          QStringLiteral("deg")});
    cmd.parser.addOption({{QStringLiteral("p"), QStringLiteral("pages")},
                          QStringLiteral("Optional 1-based page list to rotate (default: all)"),
                          QStringLiteral("spec")});
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output PDF path"), QStringLiteral("path")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString degStr = cmd.parser.value(QStringLiteral("degrees"));
    const QString output = cmd.parser.value(QStringLiteral("output"));
    if (input.isEmpty() || degStr.isEmpty() || output.isEmpty())
        return fail(QStringLiteral("Usage: sheaf rotate <pdf> --degrees <90|180|270|-90> [--pages <spec>] -o <output.pdf>"));

    bool okDeg = false;
    const int deg = degStr.toInt(&okDeg);
    if (!okDeg || deg % 90 != 0)
        return fail(QStringLiteral("Degrees must be a multiple of 90 (90, 180, 270, or -90)."));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    QList<pdfops::PageSpec> outPages = info->pages;
    int rotatedCount = 0;
    const QString spec = cmd.parser.value(QStringLiteral("pages"));
    if (spec.isEmpty()) {
        for (auto &p : outPages) {
            p.extraRotation = pdfops::normalizeRotation(p.extraRotation + deg);
            ++rotatedCount;
        }
    } else {
        auto selections = pdfops::parsePageRanges(spec, outPages.size(), &err);
        if (!selections)
            return fail(err);
        for (const auto &sel : *selections) {
            outPages[sel.pageIndex].extraRotation = pdfops::normalizeRotation(outPages[sel.pageIndex].extraRotation + deg);
            ++rotatedCount;
        }
    }

    if (!pdfops::writePdf(outPages, output, &err))
        return fail(err);

    const qint64 bytes = QFileInfo(output).size();
    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("output"), QFileInfo(output).absoluteFilePath()},
            {QStringLiteral("rotatedPages"), rotatedCount},
            {QStringLiteral("degrees"), pdfops::normalizeRotation(deg)},
            {QStringLiteral("bytes"), bytes},
        });
    } else {
        printLine(stdout, QString("Rotated %1 pages by %2° into %3 (%4)")
                              .arg(rotatedCount)
                              .arg(pdfops::normalizeRotation(deg))
                              .arg(output, pdfops::formatBytesEn(bytes)));
    }
    return 0;
}

int cmdSplit(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("split"), QStringLiteral("Split a PDF into multiple files in an output directory."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output directory"), QStringLiteral("dir")});
    cmd.parser.addOption({QStringLiteral("every"), QStringLiteral("Pages per output file (default: 1)"), QStringLiteral("n"), QStringLiteral("1")});
    cmd.parser.addOption({QStringLiteral("ranges"), QStringLiteral("Explicit range groups, e.g. '1-3, 4-6'"), QStringLiteral("spec")});
    cmd.parser.addOption({QStringLiteral("prefix"), QStringLiteral("Filename prefix (default: input file stem)"), QStringLiteral("name")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString outDir = cmd.parser.value(QStringLiteral("output"));
    if (input.isEmpty() || outDir.isEmpty())
        return fail(QStringLiteral("Usage: sheaf split <pdf> -o <outdir> [--every <n> | --ranges <spec>]"));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    QList<QList<int>> groups;
    if (cmd.parser.isSet(QStringLiteral("ranges"))) {
        auto parsed = pdfops::parseSplitRanges(cmd.parser.value(QStringLiteral("ranges")), info->pages.size(), &err);
        if (!parsed)
            return fail(err);
        groups = *parsed;
    } else {
        bool okN = false;
        const int every = cmd.parser.value(QStringLiteral("every")).toInt(&okN);
        if (!okN || every < 1)
            return fail(QStringLiteral("--every must be a positive integer."));
        for (int start = 0; start < info->pages.size(); start += every) {
            QList<int> chunk;
            for (int i = start; i < std::min(static_cast<int>(info->pages.size()), start + every); ++i)
                chunk.append(i);
            groups.append(chunk);
        }
    }

    if (!QDir().mkpath(outDir))
        return fail(QString("Could not create output directory %1.").arg(outDir));

    const QString prefix = cmd.parser.isSet(QStringLiteral("prefix"))
                               ? cmd.parser.value(QStringLiteral("prefix"))
                               : QFileInfo(input).completeBaseName();
    const int pad = std::max(2, static_cast<int>(QString::number(groups.size()).size()));

    QJsonArray filesJson;
    for (int g = 0; g < groups.size(); ++g) {
        QList<pdfops::PageSpec> subset;
        for (int idx : groups[g])
            subset.append(info->pages.at(idx));
        const QString outPath = QDir(outDir).filePath(QString("%1-%2.pdf").arg(prefix).arg(g + 1, pad, 10, QLatin1Char('0')));
        if (!pdfops::writePdf(subset, outPath, &err))
            return fail(err);
        filesJson.append(QJsonObject{
            {QStringLiteral("path"), QFileInfo(outPath).absoluteFilePath()},
            {QStringLiteral("pages"), static_cast<int>(subset.size())},
            {QStringLiteral("bytes"), QFileInfo(outPath).size()},
        });
    }

    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("directory"), QFileInfo(outDir).absoluteFilePath()},
            {QStringLiteral("count"), static_cast<int>(filesJson.size())},
            {QStringLiteral("files"), filesJson},
        });
    } else {
        printLine(stdout, QString("Split %1 into %2 files in %3").arg(info->name).arg(filesJson.size()).arg(outDir));
    }
    return 0;
}

int cmdCompress(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("compress"), QStringLiteral("Compress a PDF using Ghostscript presets (screen, ebook, printer)."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output PDF path"), QStringLiteral("path")});
    cmd.parser.addOption({QStringLiteral("preset"),
                          QStringLiteral("Preset: screen (72 dpi), ebook (150 dpi), or printer (300 dpi)"),
                          QStringLiteral("name"),
                          QStringLiteral("ebook")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString output = cmd.parser.value(QStringLiteral("output"));
    const QString preset = cmd.parser.value(QStringLiteral("preset")).toLower();
    if (input.isEmpty() || output.isEmpty())
        return fail(QStringLiteral("Usage: sheaf compress <pdf> -o <output.pdf> [--preset screen|ebook|printer]"));

    QString err;
    auto res = pdfops::compressPdfFile(input, output, preset, &err);
    if (!res)
        return fail(err);

    const double savedPct = res->beforeBytes > 0
                                ? std::round(1000.0 * (res->beforeBytes - res->afterBytes) / res->beforeBytes) / 10.0
                                : 0.0;
    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("output"), QFileInfo(output).absoluteFilePath()},
            {QStringLiteral("preset"), preset},
            {QStringLiteral("pages"), res->pages},
            {QStringLiteral("beforeBytes"), res->beforeBytes},
            {QStringLiteral("afterBytes"), res->afterBytes},
            {QStringLiteral("savedPercent"), savedPct},
        });
    } else {
        printLine(stdout, QString("Compressed %1 → %2 (%3 → %4, %5% saved)")
                              .arg(input, output, pdfops::formatBytesEn(res->beforeBytes),
                                   pdfops::formatBytesEn(res->afterBytes))
                              .arg(savedPct, 0, 'f', 1));
    }
    return 0;
}

int cmdRender(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("render"), QStringLiteral("Render PDF pages to PNG images."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output directory"), QStringLiteral("dir")});
    cmd.parser.addOption({{QStringLiteral("p"), QStringLiteral("pages")}, QStringLiteral("Optional page expression (default: all)"), QStringLiteral("spec")});
    cmd.parser.addOption({QStringLiteral("width"), QStringLiteral("Image width in pixels (default: 1200)"), QStringLiteral("px"), QStringLiteral("1200")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString outDir = cmd.parser.value(QStringLiteral("output"));
    if (input.isEmpty() || outDir.isEmpty())
        return fail(QStringLiteral("Usage: sheaf render <pdf> -o <outdir> [--pages <spec>] [--width <px>]"));

    bool okW = false;
    const int width = cmd.parser.value(QStringLiteral("width")).toInt(&okW);
    if (!okW || width < 16 || width > 4000)
        return fail(QStringLiteral("--width must be between 16 and 4000."));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    QList<pdfops::PageSelection> selections;
    if (cmd.parser.isSet(QStringLiteral("pages"))) {
        auto parsed = pdfops::parsePageRanges(cmd.parser.value(QStringLiteral("pages")), info->pages.size(), &err);
        if (!parsed)
            return fail(err);
        selections = *parsed;
    } else {
        for (int i = 0; i < info->pages.size(); ++i)
            selections.append({i, 0});
    }

    if (!QDir().mkpath(outDir))
        return fail(QString("Could not create output directory %1.").arg(outDir));

    const QString stem = QFileInfo(input).completeBaseName();
    const int pad = std::max(2, static_cast<int>(QString::number(info->pages.size()).size()));
    QJsonArray imagesJson;

    for (const auto &sel : selections) {
        const QImage img = pdfops::renderPageImage(info->path, info->isImage, sel.pageIndex, width, sel.extraRotation);
        if (img.isNull())
            return fail(QString("Could not render page %1.").arg(sel.pageIndex + 1));
        const QString outPath = QDir(outDir).filePath(QString("%1-p%2.png").arg(stem).arg(sel.pageIndex + 1, pad, 10, QLatin1Char('0')));
        if (!img.save(outPath, "PNG"))
            return fail(QString("Could not write %1.").arg(outPath));
        imagesJson.append(QJsonObject{
            {QStringLiteral("page"), sel.pageIndex + 1},
            {QStringLiteral("path"), QFileInfo(outPath).absoluteFilePath()},
            {QStringLiteral("width"), img.width()},
            {QStringLiteral("height"), img.height()},
        });
    }

    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("directory"), QFileInfo(outDir).absoluteFilePath()},
            {QStringLiteral("images"), imagesJson},
        });
    } else {
        printLine(stdout, QString("Rendered %1 pages into %2").arg(imagesJson.size()).arg(outDir));
    }
    return 0;
}

int cmdText(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("text"), QStringLiteral("Extract text from all or selected pages of a PDF."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("p"), QStringLiteral("pages")},
                          QStringLiteral("Optional 1-based page expression (default: all)"),
                          QStringLiteral("spec")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    if (input.isEmpty())
        return fail(QStringLiteral("Usage: sheaf text <pdf> [--pages <spec>]"));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    QList<int> indices;
    if (cmd.parser.isSet(QStringLiteral("pages"))) {
        auto parsed = pdfops::parsePageRanges(cmd.parser.value(QStringLiteral("pages")), info->pages.size(), &err);
        if (!parsed)
            return fail(err);
        for (const auto &sel : *parsed)
            indices.append(sel.pageIndex);
    } else {
        for (int i = 0; i < info->pages.size(); ++i)
            indices.append(i);
    }

    QJsonArray pagesJson;
    for (int idx : indices) {
        const QString txt = pdfops::extractPageText(info->pages.at(idx));
        pagesJson.append(QJsonObject{{QStringLiteral("page"), idx + 1}, {QStringLiteral("text"), txt}});
        if (!cmd.isJson()) {
            if (indices.size() > 1)
                printLine(stdout, QString("=== Page %1 ===").arg(idx + 1));
            printLine(stdout, txt);
        }
    }
    if (cmd.isJson()) {
        printJson({{QStringLiteral("path"), info->path}, {QStringLiteral("pages"), pagesJson}});
    }
    return 0;
}

int cmdSearch(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("search"), QStringLiteral("Search text across a PDF and return matching pages and boxes."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addPositionalArgument(QStringLiteral("query"), QStringLiteral("Text to search for"), QStringLiteral("<query>"));
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString query = cmd.parser.positionalArguments().value(2);
    if (input.isEmpty() || query.isEmpty())
        return fail(QStringLiteral("Usage: sheaf search <pdf> <query>"));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    const QList<pdfops::SearchHit> hits = pdfops::searchPages(info->pages, query);
    QJsonArray hitsJson;
    for (const auto &h : hits) {
        hitsJson.append(QJsonObject{
            {QStringLiteral("page"), h.pageIndex + 1},
            {QStringLiteral("x"), std::round(h.rect.x() * 10000.0) / 10000.0},
            {QStringLiteral("y"), std::round(h.rect.y() * 10000.0) / 10000.0},
            {QStringLiteral("w"), std::round(h.rect.width() * 10000.0) / 10000.0},
            {QStringLiteral("h"), std::round(h.rect.height() * 10000.0) / 10000.0},
        });
    }

    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("path"), info->path},
            {QStringLiteral("query"), query},
            {QStringLiteral("count"), static_cast<int>(hits.size())},
            {QStringLiteral("matches"), hitsJson},
        });
    } else {
        printLine(stdout, QString("Found %1 matches for \"%2\" in %3").arg(hits.size()).arg(query, info->name));
        for (const auto &h : hits)
            printLine(stdout, QString("  page %1").arg(h.pageIndex + 1));
    }
    return 0;
}

int cmdSignatures(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("signatures"), QStringLiteral("List saved signatures (including imported Signed signatures)."));
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    SignatureLibrary lib;
    QJsonArray arr;
    for (const QVariant &v : lib.signatures()) {
        const QVariantMap m = v.toMap();
        arr.append(QJsonObject{
            {QStringLiteral("name"), m.value(QStringLiteral("name")).toString()},
            {QStringLiteral("path"), m.value(QStringLiteral("path")).toString()},
            {QStringLiteral("readOnly"), m.value(QStringLiteral("readOnly")).toBool()},
        });
        if (!cmd.isJson())
            printLine(stdout, QString("%1  %2").arg(m.value(QStringLiteral("name")).toString(), m.value(QStringLiteral("path")).toString()));
    }
    if (cmd.isJson())
        printJson({{QStringLiteral("directory"), lib.directory()}, {QStringLiteral("signatures"), arr}});
    else if (arr.isEmpty())
        printLine(stdout, QStringLiteral("No saved signatures yet."));
    return 0;
}

int cmdSign(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("sign"), QStringLiteral("Stamp a signature, text, date, or checkmark onto a PDF page."));
    cmd.parser.addPositionalArgument(QStringLiteral("pdf"), QStringLiteral("Source PDF"), QStringLiteral("<pdf>"));
    cmd.parser.addOption({{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output PDF path"), QStringLiteral("path")});
    cmd.parser.addOption({{QStringLiteral("p"), QStringLiteral("page")}, QStringLiteral("1-based page number (default: 1)"), QStringLiteral("n"), QStringLiteral("1")});
    cmd.parser.addOption({QStringLiteral("signature"), QStringLiteral("Saved signature name or image path"), QStringLiteral("name")});
    cmd.parser.addOption({QStringLiteral("text"), QStringLiteral("Text to stamp"), QStringLiteral("str")});
    cmd.parser.addOption({QStringLiteral("date"), QStringLiteral("Stamp today's ISO date")});
    cmd.parser.addOption({QStringLiteral("check"), QStringLiteral("Stamp a checkmark")});
    cmd.parser.addOption({QStringLiteral("x"), QStringLiteral("Normalized horizontal position 0..1 (default: 0.5)"), QStringLiteral("num"), QStringLiteral("0.5")});
    cmd.parser.addOption({QStringLiteral("y"), QStringLiteral("Normalized vertical position 0..1 (default: 0.78)"), QStringLiteral("num"), QStringLiteral("0.78")});
    cmd.parser.addOption({QStringLiteral("width"), QStringLiteral("Normalized stamp width 0..1 (default: 0.26)"), QStringLiteral("num"), QStringLiteral("0.26")});
    cmd.parser.addOption({QStringLiteral("size"), QStringLiteral("Font size in pt for text/date (default: 13)"), QStringLiteral("pt"), QStringLiteral("13")});
    cmd.parser.addOption({QStringLiteral("color"), QStringLiteral("Ink hex color (default: #111827)"), QStringLiteral("hex"), QStringLiteral("#111827")});
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    const QString input = cmd.parser.positionalArguments().value(1);
    const QString output = cmd.parser.value(QStringLiteral("output"));
    if (input.isEmpty() || output.isEmpty())
        return fail(QStringLiteral("Usage: sheaf sign <pdf> -o <out.pdf> (--signature <name> | --text <str> | --date | --check)"));

    QString err;
    auto info = pdfops::inspectFile(input, &err);
    if (!info)
        return fail(err);

    const int pageNum = cmd.parser.value(QStringLiteral("page")).toInt();
    if (pageNum < 1 || pageNum > info->pages.size())
        return fail(QString("Page %1 is out of bounds (1–%2).").arg(pageNum).arg(info->pages.size()));

    const qreal cx = std::clamp(cmd.parser.value(QStringLiteral("x")).toDouble(), 0.0, 1.0);
    const qreal cy = std::clamp(cmd.parser.value(QStringLiteral("y")).toDouble(), 0.0, 1.0);
    const qreal w = std::clamp(cmd.parser.value(QStringLiteral("width")).toDouble(), 0.02, 0.95);
    const qreal sizePt = std::clamp(cmd.parser.value(QStringLiteral("size")).toDouble(), 6.0, 72.0);
    const QString color = cmd.parser.value(QStringLiteral("color"));

    pdfops::PageStamp st;
    st.colorHex = color;
    st.fontSizePt = sizePt;

    const auto &targetPage = info->pages.at(pageNum - 1);
    const qreal pageAspect = targetPage.heightPt > 0 ? (targetPage.widthPt / targetPage.heightPt) : (612.0 / 792.0);

    if (cmd.parser.isSet(QStringLiteral("signature"))) {
        const QString sigArg = cmd.parser.value(QStringLiteral("signature"));
        SignatureLibrary lib;
        QImage img = lib.image(sigArg);
        if (img.isNull() && QFileInfo::exists(sigArg))
            img = SignatureLibrary::extractInkFromPaper(QImage(sigArg));
        if (img.isNull())
            return fail(QString("Could not find signature '%1'.").arg(sigArg));
        const qreal sigAspect = img.height() > 0 ? double(img.width()) / img.height() : 2.8;
        st.kind = QStringLiteral("signature");
        st.signatureName = sigArg;
        st.resolvedImage = img;
        st.w = w;
        st.h = std::clamp((w * pageAspect) / std::max<qreal>(0.4, sigAspect), 0.03, 0.35);
    } else if (cmd.parser.isSet(QStringLiteral("check"))) {
        st.kind = QStringLiteral("check");
        st.w = std::min<qreal>(w, 0.08);
        st.h = std::clamp(st.w * pageAspect, 0.02, 0.10);
    } else if (cmd.parser.isSet(QStringLiteral("date"))) {
        st.kind = QStringLiteral("text");
        st.text = QDate::currentDate().toString(Qt::ISODate);
        st.w = w;
        st.h = 0.045;
    } else if (cmd.parser.isSet(QStringLiteral("text"))) {
        st.kind = QStringLiteral("text");
        st.text = cmd.parser.value(QStringLiteral("text"));
        st.w = w;
        st.h = 0.05;
    } else {
        return fail(QStringLiteral("Specify one of --signature, --text, --date, or --check."));
    }

    st.x = std::clamp(cx - st.w * 0.5, 0.0, 1.0 - st.w);
    st.y = std::clamp(cy - st.h * 0.5, 0.0, 1.0 - st.h);

    QList<pdfops::PageSpec> outPages = info->pages;
    outPages[pageNum - 1].stamps.append(st);

    if (!pdfops::writePdf(outPages, output, &err))
        return fail(err);

    const qint64 bytes = QFileInfo(output).size();
    if (cmd.isJson()) {
        printJson({
            {QStringLiteral("output"), QFileInfo(output).absoluteFilePath()},
            {QStringLiteral("page"), pageNum},
            {QStringLiteral("kind"), st.kind},
            {QStringLiteral("bytes"), bytes},
        });
    } else {
        printLine(stdout, QString("Stamped %1 on page %2 -> %3 (%4)")
                              .arg(st.kind)
                              .arg(pageNum)
                              .arg(output, pdfops::formatBytesEn(bytes)));
    }
    return 0;
}

int cmdSkill(const QStringList &arguments) {
    CliCmd cmd(QStringLiteral("skill"), QStringLiteral("Print the agent skill, or install it with: sheaf skill install."));
    cmd.parser.addPositionalArgument(QStringLiteral("install"),
                                     QStringLiteral("Write to ~/.agents/skills/sheaf and link into ~/.claude/skills"),
                                     QStringLiteral("[install]"));
    cmd.addJsonOption();
    cmd.parser.process(arguments);

    QFile bundled(QStringLiteral(":/skill.md"));
    if (!bundled.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Bundled skill is missing."));
    const QByteArray text = bundled.readAll();

    const QString action = cmd.parser.positionalArguments().value(1);
    if (action.isEmpty()) {
        if (cmd.isJson())
            printJson({{QStringLiteral("skill"), QString::fromUtf8(text)}});
        else
            fputs(text.constData(), stdout);
        return 0;
    }
    if (action != QLatin1String("install"))
        return fail(QStringLiteral("Use 'sheaf skill' to print the skill, or 'sheaf skill install'."));

    const QDir home = QDir::home();
    const QString dir = home.filePath(QStringLiteral(".agents/skills/sheaf"));
    QSaveFile file(dir + QStringLiteral("/SKILL.md"));
    file.setDirectWriteFallback(false);
    if (!QDir().mkpath(dir) || !file.open(QIODevice::WriteOnly) || file.write(text) < 0 || !file.commit())
        return fail(QString("Could not write %1.").arg(file.fileName()));

    QJsonObject result{{QStringLiteral("installed"), file.fileName()}};
    if (!cmd.isJson())
        printLine(stdout, QString("Installed %1").arg(file.fileName()));

    if (home.exists(QStringLiteral(".claude"))) {
        const QString link = home.filePath(QStringLiteral(".claude/skills/sheaf"));
        const QFileInfo existing(link);
        if (existing.isSymLink())
            QFile::remove(link);
        else if (existing.exists())
            return fail(QString("%1 exists and is not a symlink; leaving it alone.").arg(link));
        if (!home.mkpath(QStringLiteral(".claude/skills"))
            || !QFile::link(QStringLiteral("../../.agents/skills/sheaf"), link)) {
            return fail(QString("Could not link %1.").arg(link));
        }
        result.insert(QStringLiteral("linked"), link);
        if (!cmd.isJson())
            printLine(stdout, QString("Linked %1").arg(link));
    }

    if (cmd.isJson())
        printJson(result);
    return 0;
}

int cmdHelp(const QStringList &arguments) {
    const QString topic = arguments.value(2);
    if (isCliCommand(topic) && topic != QLatin1String("help"))
        return runCli({arguments[0], topic, QStringLiteral("--help")});
    printLine(stdout, QStringLiteral("Usage: sheaf [command] [options]\n\n") + cliSummary());
    return 0;
}

} // namespace

QString cliSummary() {
    return QStringLiteral(
        "App:\n"
        "  sheaf [files...]                  Open Sheaf, loading PDFs or images if given\n"
        "  sheaf open [files...]             Same as above\n\n"
        "Commands that need no display (sheaf help <command> for options):\n"
        "  info <file>                       Page count, file size, and page dimensions\n"
        "  text <pdf> [--pages <spec>]       Extract text from pages\n"
        "  search <pdf> <query>              Search text across pages\n"
        "  merge <in1> <in2>... -o <out>     Merge PDFs and images into one PDF\n"
        "  extract <pdf> --pages <spec> -o   Extract, reorder, or rotate pages\n"
        "  rotate <pdf> --degrees <deg> -o   Rotate all or selected pages\n"
        "  split <pdf> -o <outdir>           Split into multiple PDFs (--every or --ranges)\n"
        "  compress <pdf> -o <out>           Compress via Ghostscript (--preset screen|ebook|printer)\n"
        "  render <pdf> -o <outdir>          Render pages to PNG images\n"
        "  signatures                        List saved signatures\n"
        "  sign <pdf> -o <out>               Stamp signature, text, date, or checkmark\n"
        "  skill [install]                   Print or install the agent skill");
}

bool isCliCommand(const QString &word) {
    static const QStringList commands = {
        QStringLiteral("info"),
        QStringLiteral("text"),
        QStringLiteral("search"),
        QStringLiteral("merge"),
        QStringLiteral("extract"),
        QStringLiteral("rotate"),
        QStringLiteral("split"),
        QStringLiteral("compress"),
        QStringLiteral("render"),
        QStringLiteral("signatures"),
        QStringLiteral("sign"),
        QStringLiteral("skill"),
        QStringLiteral("help"),
    };
    return commands.contains(word);
}

int runCli(const QStringList &arguments) {
    const QString cmd = arguments.value(1);
    if (cmd == QLatin1String("info"))
        return cmdInfo(arguments);
    if (cmd == QLatin1String("text"))
        return cmdText(arguments);
    if (cmd == QLatin1String("search"))
        return cmdSearch(arguments);
    if (cmd == QLatin1String("merge"))
        return cmdMerge(arguments);
    if (cmd == QLatin1String("extract"))
        return cmdExtract(arguments);
    if (cmd == QLatin1String("rotate"))
        return cmdRotate(arguments);
    if (cmd == QLatin1String("split"))
        return cmdSplit(arguments);
    if (cmd == QLatin1String("compress"))
        return cmdCompress(arguments);
    if (cmd == QLatin1String("render"))
        return cmdRender(arguments);
    if (cmd == QLatin1String("signatures"))
        return cmdSignatures(arguments);
    if (cmd == QLatin1String("sign"))
        return cmdSign(arguments);
    if (cmd == QLatin1String("skill"))
        return cmdSkill(arguments);
    return cmdHelp(arguments);
}
