#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNativeGestureEvent>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

#include "backend.h"
#include "filepicker.h"
#include "pageprovider.h"
#include "pdfops.h"
#include "signatures.h"
#include "theme.h"
#include "translator.h"

namespace {

bool writeBytes(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

bool makeSamplePdf(const QString &path, int pageCount, bool embedBitmap = false) {
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::Letter));
    writer.setResolution(150);
    QPainter painter(&writer);
    if (!painter.isActive())
        return false;

    const QList<QColor> accents = {QColor("#2b6cb0"), QColor("#2f855a"), QColor("#c05621"), QColor("#6b46c1")};
    for (int i = 0; i < pageCount; ++i) {
        if (i > 0)
            writer.newPage();
        const QRect bounds(0, 0, writer.width(), writer.height());
        painter.fillRect(bounds, Qt::white);
        painter.fillRect(QRect(80, 80, bounds.width() - 160, 140), accents[i % accents.size()]);
        painter.setPen(Qt::white);
        QFont f = painter.font();
        f.setPointSize(28);
        f.setBold(true);
        painter.setFont(f);
        painter.drawText(QRect(110, 95, bounds.width() - 220, 110), Qt::AlignVCenter | Qt::AlignLeft,
                         QString("Sample Document — Page %1").arg(i + 1));

        painter.setPen(QColor("#222222"));
        f.setPointSize(14);
        f.setBold(false);
        painter.setFont(f);
        for (int line = 0; line < 10; ++line) {
            painter.fillRect(QRect(90, 290 + line * 64, bounds.width() - 180 - (line % 3) * 140, 20),
                             QColor("#d9dde6"));
        }

        if (embedBitmap) {
            QImage photo(600, 400, QImage::Format_RGB32);
            for (int y = 0; y < photo.height(); ++y) {
                for (int x = 0; x < photo.width(); ++x)
                    photo.setPixelColor(x, y, QColor((x + i * 40) % 256, (y * 2) % 256, 160));
            }
            painter.drawImage(QRect(90, 960, bounds.width() - 180, 420), photo);
        }
    }
    painter.end();
    return QFileInfo::exists(path);
}

bool makeSampleImage(const QString &path, int w, int h, const QColor &fill) {
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(fill);
    QPainter p(&img);
    p.setPen(Qt::white);
    p.fillRect(QRect(w / 6, h / 6, w * 2 / 3, h * 2 / 3), fill.darker(130));
    p.end();
    return img.save(path, "PNG");
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    writeBytes(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                            + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it a count.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakeFilePicker final : public FilePicker {
public:
    explicit FakeFilePicker(QObject *parent = nullptr) : FilePicker(parent) {}

    QList<QUrl> nextOpenUrls;
    QUrl nextSaveUrl;
    QUrl nextFolderUrl;
    QUrl nextImageUrl;
    QString lastSaveTag;
    QString lastFolderTag;
    int saveCalls = 0;
    int folderCalls = 0;

    void openInputs(bool append, const QString &) override {
        if (!nextOpenUrls.isEmpty())
            emit inputsSelected(nextOpenUrls, append);
    }

    void savePdf(const QUrl &, const QString &, const QString &, const QString &tag) override {
        ++saveCalls;
        lastSaveTag = tag;
        if (!nextSaveUrl.isEmpty())
            emit saveSelected(nextSaveUrl, tag);
    }

    void chooseFolder(const QString &, const QString &, const QString &tag) override {
        ++folderCalls;
        lastFolderTag = tag;
        if (!nextFolderUrl.isEmpty())
            emit folderSelected(nextFolderUrl, tag);
    }

    void openImage(const QString &, const QString &, const QString &tag) override {
        if (!nextImageUrl.isEmpty())
            emit imageSelected(nextImageUrl, tag);
    }
};

} // namespace

class SheafTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        qmlRegisterType<SignaturePad>("Sheaf", 1, 0, "SignaturePad");
    }

    void signatureLibraryAndVectorPdfStamping() {
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath("contract.pdf");
        QVERIFY(makeSamplePdf(pdfPath, 2));

        // Test paper-background ink extraction on a white-paper scan.
        QImage scan(240, 100, QImage::Format_RGB32);
        scan.fill(Qt::white);
        QPainter sp(&scan);
        sp.setPen(QPen(QColor("#111827"), 5));
        sp.drawLine(30, 60, 200, 40);
        sp.end();
        const QImage extracted = SignatureLibrary::extractInkFromPaper(scan);
        QVERIFY(!extracted.isNull());
        QCOMPARE(qAlpha(extracted.pixel(0, 0)), 0); // Transparent margin

        // Test SignatureLibrary typed signature + pad drawing.
        SignatureLibrary lib(dir.filePath("sigs"), false);
        QString err;
        QVERIFY2(lib.createTyped("Primary", "Alex Morgan", QColor("#1d4ed8"), &err), qPrintable(err));
        QCOMPARE(lib.signatures().size(), 1);
        QVERIFY(!lib.image("Primary").isNull());

        SignaturePad pad;
        pad.setWidth(300);
        pad.setHeight(120);
        pad.beginStroke(20, 70);
        pad.addPoint(120, 40);
        pad.addPoint(240, 80);
        pad.endStroke();
        QVERIFY(!pad.empty());
        QVERIFY(!pad.renderImage().isNull());

        FakeFilePicker picker;
        PageProvider provider;
        Backend backend(&picker, &provider, &lib);
        QVERIFY(backend.openPaths({pdfPath}, false));
        QVERIFY(!backend.dirty());

        // Place signature, text, date, and checkmark on page 0; move & edit; save atomically.
        backend.setSignMode(true);
        const int sigId = backend.placeSignature(0, 0.35, 0.80);
        QVERIFY(sigId > 0);
        const int textId = backend.placeText(0, 0.72, 0.80, "Approved 2026");
        QVERIFY(textId > 0);
        const int dateId = backend.placeDate(0, 0.72, 0.88);
        QVERIFY(dateId > 0);
        const int chkId = backend.placeCheck(0, 0.15, 0.80);
        QVERIFY(chkId > 0);
        QVERIFY(backend.dirty());

        backend.moveStamp(0, sigId, 0.25, 0.76);
        backend.updateStampText(0, textId, "Verified Stamp Text");

        const QString signedOut = dir.filePath("contract-signed.pdf");
        picker.nextSaveUrl = QUrl::fromLocalFile(signedOut);
        backend.requestSave(false);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy() && QFileInfo::exists(signedOut), 10000);
        QVERIFY(!backend.dirty());

        // Stamped text is real searchable vector text inside the saved PDF!
        auto outInfo = pdfops::inspectFile(signedOut, &err);
        QVERIFY2(outInfo.has_value(), qPrintable(err));
        QCOMPARE(outInfo->pages.size(), 2);
        const QString outText = pdfops::extractPageText(outInfo->pages[0]);
        QVERIFY2(outText.contains("Verified Stamp Text"), qPrintable(outText));
    }

    void pdfOpsInspectMergeDuplicateRotateAndInPlaceSave() {
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath("doc.pdf");
        const QString imgPath = dir.filePath("photo.png");
        QVERIFY(makeSamplePdf(pdfPath, 3));
        QVERIFY(makeSampleImage(imgPath, 800, 500, QColor("#3182ce")));

        QString err;
        auto pdfInfo = pdfops::inspectFile(pdfPath, &err);
        QVERIFY2(pdfInfo.has_value(), qPrintable(err));
        QCOMPARE(pdfInfo->pages.size(), 3);
        QVERIFY(!pdfInfo->isImage);

        auto imgInfo = pdfops::inspectFile(imgPath, &err);
        QVERIFY2(imgInfo.has_value(), qPrintable(err));
        QCOMPARE(imgInfo->pages.size(), 1);
        QVERIFY(imgInfo->isImage);
        QVERIFY(imgInfo->pages[0].widthPt > imgInfo->pages[0].heightPt);

        // Duplicate page 1 and rotate only the second copy by 90°, then append the PNG image.
        QList<pdfops::PageSpec> assembled;
        assembled.append(pdfInfo->pages[0]);
        pdfops::PageSpec rotatedCopy = pdfInfo->pages[0];
        rotatedCopy.extraRotation = 90;
        assembled.append(rotatedCopy);
        assembled.append(pdfInfo->pages[2]);
        assembled.append(imgInfo->pages[0]);

        const QString outPath = dir.filePath("merged.pdf");
        QVERIFY2(pdfops::writePdf(assembled, outPath, &err), qPrintable(err));

        auto merged = pdfops::inspectFile(outPath, &err);
        QVERIFY2(merged.has_value(), qPrintable(err));
        QCOMPARE(merged->pages.size(), 4);
        // Copy 1 stayed portrait; copy 2 became landscape.
        QVERIFY(merged->pages[0].widthPt < merged->pages[0].heightPt);
        QVERIFY(merged->pages[1].widthPt > merged->pages[1].heightPt);
        // Image page rendered cleanly as a landscape PDF page.
        QVERIFY(merged->pages[3].widthPt > merged->pages[3].heightPt);

        // Atomic in-place overwrite back onto outPath itself succeeds safely.
        QList<pdfops::PageSpec> trimmed = {merged->pages[0], merged->pages[2]};
        QVERIFY2(pdfops::writePdf(trimmed, outPath, &err), qPrintable(err));
        auto reloaded = pdfops::inspectFile(outPath, &err);
        QVERIFY(reloaded.has_value());
        QCOMPARE(reloaded->pages.size(), 2);
    }

    void pdfOpsParsesRangesAndSplitSpecs() {
        QString err;
        auto sel = pdfops::parsePageRanges("1, 3-5, 2r90, end-4", 6, &err);
        QVERIFY2(sel.has_value(), qPrintable(err));
        QCOMPARE(sel->size(), 8);
        QCOMPARE(sel->at(0).pageIndex, 0);
        QCOMPARE(sel->at(4).pageIndex, 1);
        QCOMPARE(sel->at(4).extraRotation, 90);
        QCOMPARE(sel->at(5).pageIndex, 5);
        QCOMPARE(sel->at(7).pageIndex, 3);

        QVERIFY(!pdfops::parsePageRanges("0-2", 6, &err).has_value());
        QVERIFY(!pdfops::parsePageRanges("1r45", 6, &err).has_value());
        QVERIFY(!pdfops::parsePageRanges("9", 6, &err).has_value());

        auto groups = pdfops::parseSplitRanges("1-2, 3-5, 6", 6, &err);
        QVERIFY2(groups.has_value(), qPrintable(err));
        QCOMPARE(groups->size(), 3);
        QCOMPARE(groups->at(0), QList<int>({0, 1}));
        QCOMPARE(groups->at(1), QList<int>({2, 3, 4}));
        QCOMPARE(groups->at(2), QList<int>({5}));
    }

    void pdfOpsCompressesViaGhostscript() {
        QTemporaryDir dir;
        const QString src = dir.filePath("big.pdf");
        const QString dst = dir.filePath("small.pdf");
        QVERIFY(makeSamplePdf(src, 2, true));

        QString err;
        auto res = pdfops::compressPdfFile(src, dst, "screen", &err);
        QVERIFY2(res.has_value(), qPrintable(err));
        QCOMPARE(res->pages, 2);
        QVERIFY(res->beforeBytes > 0);
        QVERIFY(res->afterBytes > 0);
        QVERIFY(QFileInfo::exists(dst));
    }

    void pdfOpsSearchAndTextExtractionWithRotation() {
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath("searchable.pdf");
        QVERIFY(makeSamplePdf(pdfPath, 3));

        QString err;
        auto info = pdfops::inspectFile(pdfPath, &err);
        QVERIFY2(info.has_value(), qPrintable(err));

        // Full-text search across all pages.
        const auto hits = pdfops::searchPages(info->pages, "Sample Document");
        QCOMPARE(hits.size(), 3);
        QCOMPARE(hits[0].pageIndex, 0);
        QCOMPARE(hits[1].pageIndex, 1);
        QCOMPARE(hits[2].pageIndex, 2);

        // Rotated page search coordinates transform cleanly into display space.
        QList<pdfops::PageSpec> rotatedPages = info->pages;
        rotatedPages[0].extraRotation = 90;
        const auto rotHits = pdfops::searchPages(rotatedPages, "Page 1");
        QCOMPARE(rotHits.size(), 1);
        const QRectF unrot = pdfops::unrotateNormalizedRect(rotHits[0].rect, 90);
        QVERIFY(unrot.top() < 0.35);

        // Text extraction works both on full page and on rotated display region.
        const QString fullText = pdfops::extractPageText(info->pages[1]);
        QVERIFY(fullText.contains("Page 2"));
        const QString regionText = pdfops::extractPageText(rotatedPages[0], rotHits[0].rect.adjusted(-0.02, -0.02, 0.02, 0.02));
        QVERIFY(regionText.contains("Page 1"));
    }

    void backendEditUndoRedoAndAsyncOperations() {
        QTemporaryDir dir;
        const QString pdfA = dir.filePath("a.pdf");
        const QString pdfB = dir.filePath("b.pdf");
        QVERIFY(makeSamplePdf(pdfA, 3, true));
        QVERIFY(makeSamplePdf(pdfB, 2));

        FakeFilePicker picker;
        PageProvider provider;
        Backend backend(&picker, &provider);

        QVERIFY(backend.openPaths({pdfA}, false));
        QCOMPARE(backend.pageCount(), 3);
        QVERIFY(!backend.dirty());
        // Opening a single PDF enters Read mode automatically.
        QVERIFY(backend.readMode());

        // Async text search finds matches across pages and cycles cleanly.
        backend.startSearch("Sample Document");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.searching() && backend.searchMatchCount() == 3, 5000);
        QCOMPARE(backend.currentMatchIndex(), 0);
        backend.nextMatch();
        QCOMPARE(backend.currentMatchIndex(), 1);
        QCOMPARE(backend.currentIndex(), 1);
        backend.previousMatch();
        QCOMPARE(backend.currentMatchIndex(), 0);
        backend.clearSearch();
        QCOMPARE(backend.searchMatchCount(), 0);

        // Full-page text extraction & copy succeeds.
        QVERIFY(backend.copyCurrentPageText());

        // Switch to Pages mode to test organizer edits.
        backend.setReadMode(false);
        QVERIFY(!backend.readMode());

        // Rotate, check dirty, undo back to clean state.
        backend.setCurrentIndex(0);
        backend.rotateSelected(90);
        QVERIFY(backend.dirty());
        QCOMPARE(backend.currentRotation(), 90);
        backend.undo();
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.currentRotation(), 0);
        backend.redo();
        QVERIFY(backend.dirty());

        // Append a second PDF, duplicate, move, reverse, then save via picker.
        QVERIFY(backend.openPaths({pdfB}, true));
        QCOMPARE(backend.pageCount(), 5);
        QCOMPARE(backend.sourceFileCount(), 2);

        backend.setCurrentIndex(1);
        backend.duplicateSelected();
        QCOMPARE(backend.pageCount(), 6);

        backend.reverseOrder();
        QCOMPARE(backend.pageCount(), 6);

        const QString savedOut = dir.filePath("saved.pdf");
        picker.nextSaveUrl = QUrl::fromLocalFile(savedOut);
        backend.requestSave(false);
        QCOMPARE(picker.saveCalls, 1);
        QCOMPARE(picker.lastSaveTag, QString("save"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy() && QFileInfo::exists(savedOut), 10000);
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.savedPath(), QFileInfo(savedOut).canonicalFilePath());

        // Extract selected pages.
        backend.clearSelection();
        backend.toggleSelect(0);
        backend.toggleSelect(2);
        const QString extractOut = dir.filePath("extract.pdf");
        picker.nextSaveUrl = QUrl::fromLocalFile(extractOut);
        backend.requestExtractSelected();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy() && QFileInfo::exists(extractOut), 10000);
        auto exInfo = pdfops::inspectFile(extractOut);
        QVERIFY(exInfo.has_value());
        QCOMPARE(exInfo->pages.size(), 2);

        // Split every 2 pages into a folder.
        const QString splitDir = dir.filePath("parts");
        QVERIFY(QDir().mkpath(splitDir));
        picker.nextFolderUrl = QUrl::fromLocalFile(splitDir);
        QVERIFY(backend.requestSplit("every_n", 2, ""));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 10000);
        const QStringList splitFiles = QDir(splitDir).entryList({"*.pdf"}, QDir::Files, QDir::Name);
        QCOMPARE(splitFiles.size(), 3);

        // Compress asynchronously.
        const QString compOut = dir.filePath("compressed.pdf");
        picker.nextSaveUrl = QUrl::fromLocalFile(compOut);
        backend.requestCompress("screen");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy() && QFileInfo::exists(compOut), 15000);
        auto compInfo = pdfops::inspectFile(compOut);
        QVERIFY(compInfo.has_value());
        QCOMPARE(compInfo->pages.size(), 6);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(writeBytes(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                              "theme_type = \"dark\"\n"
                                                              "accent = \"#112233\"\n"
                                                              "bg = #fafafa # paper\n"
                                                              "foreground = '#202020'\n"
                                                              "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(writeBytes(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(writeBytes(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(writeBytes(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(writeBytes(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(writeBytes(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(writeBytes(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(writeBytes(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(writeBytes(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(writeBytes(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(writeBytes(dir.path() + "/language", "ru\n"));
        QVERIFY(writeBytes(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                        "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(writeBytes(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        const QString pdf = dir.filePath("sample.pdf");
        QVERIFY(makeSamplePdf(pdf, 3));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        FakeFilePicker picker;
        SignatureLibrary lib(dir.filePath("sigs"), false);
        auto *provider = new PageProvider();
        Backend backend(&picker, provider, &lib);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.addImageProvider("pages", provider);
        engine.addImageProvider("signatures", new SignatureImageProvider(&lib));
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Empty state is visible initially, with readable accent caption.
        auto *emptyState = item(window->contentItem(), "emptyState");
        QVERIFY(emptyState);
        QVERIFY(emptyState->isVisible());
        auto *openBtn = item(window->contentItem(), "emptyOpenButton");
        QVERIFY(openBtn);
        QCOMPARE(openBtn->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Open a single sample PDF: opens directly in Read mode.
        QVERIFY(backend.openPaths({pdf}, false));
        QVERIFY(backend.readMode());
        auto *readerView = item(window->contentItem(), "readerView");
        QVERIFY(readerView);
        QTRY_VERIFY(readerView->isVisible());

        // Ctrl+F opens Find bar; Escape closes it.
        auto *findBar = item(window->contentItem(), "findBar");
        QVERIFY(findBar);
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(findBar->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!findBar->isVisible());

        // T toggles Outline sidebar.
        auto *outlinePane = item(window->contentItem(), "outlinePane");
        QVERIFY(outlinePane);
        QTest::keyClick(window, Qt::Key_T);
        QTRY_VERIFY(outlinePane->isVisible());
        QTest::keyClick(window, Qt::Key_T);
        QTRY_VERIFY(!outlinePane->isVisible());

        // G opens Go-to-page dialog; Escape closes it.
        auto *goToDlg = window->findChild<QObject *>("goToPageDialog");
        QVERIFY(goToDlg);
        QTest::keyClick(window, Qt::Key_G);
        QTRY_VERIFY(goToDlg->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!goToDlg->property("visible").toBool());

        // Native trackpad pinch-to-zoom (TouchPad & Wayland pointer Mouse device) and Ctrl+trackpad scroll.
        auto *readerList = item(window->contentItem(), "readerList");
        QVERIFY(readerList);
        const QPointF readerCenter = readerList->mapToScene(QPointF(readerList->width() * 0.5, readerList->height() * 0.5));

        auto sendPinch = [&](const QPointingDevice *dev, qreal zoomDelta) {
            QNativeGestureEvent beginEv(Qt::BeginNativeGesture, dev, 2, readerCenter, readerCenter, readerCenter, 0.0, {});
            QCoreApplication::sendEvent(window, &beginEv);
            QNativeGestureEvent zoomEv(Qt::ZoomNativeGesture, dev, 2, readerCenter, readerCenter, readerCenter, zoomDelta, {});
            QCoreApplication::sendEvent(window, &zoomEv);
            QNativeGestureEvent endEv(Qt::EndNativeGesture, dev, 2, readerCenter, readerCenter, readerCenter, 0.0, {});
            QCoreApplication::sendEvent(window, &endEv);
        };

        QPointingDevice touchpad(QStringLiteral("test-touchpad"), 101, QInputDevice::DeviceType::TouchPad,
                                 QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position, 5, 0);
        const qreal beforeTouchpadPinch = readerView->property("zoomScale").toReal();
        sendPinch(&touchpad, 0.25);
        QTRY_VERIFY2(readerView->property("zoomScale").toReal() > beforeTouchpadPinch + 0.15,
                     qPrintable(QString("TouchPad pinch did not zoom: before=%1 after=%2")
                                    .arg(beforeTouchpadPinch)
                                    .arg(readerView->property("zoomScale").toReal())));
        QTRY_COMPARE(readerView->property("settledZoomScale").toReal(), readerView->property("zoomScale").toReal());

        // Also test Mouse-typed native gesture (how Wayland pointer-gestures can report pinch).
        const qreal beforeMousePinch = readerView->property("zoomScale").toReal();
        sendPinch(QPointingDevice::primaryPointingDevice(), -0.2);
        QTRY_VERIFY2(readerView->property("zoomScale").toReal() < beforeMousePinch - 0.1,
                     qPrintable(QString("Pointer-device pinch did not zoom out: before=%1 after=%2")
                                    .arg(beforeMousePinch)
                                    .arg(readerView->property("zoomScale").toReal())));

        // Smooth Ctrl+trackpad scroll zoom (Wayland sends both pixelDelta and angleDelta).
        const qreal beforeWheelZoom = readerView->property("zoomScale").toReal();
        QWheelEvent trackpadWheelEv(readerCenter, readerCenter, QPoint(0, 72), QPoint(0, 72),
                                    Qt::NoButton, Qt::ControlModifier, Qt::ScrollUpdate, false,
                                    Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &trackpadWheelEv);
        QTRY_VERIFY2(readerView->property("zoomScale").toReal() > beforeWheelZoom + 0.1,
                     qPrintable(QString("Ctrl+trackpad scroll did not zoom: before=%1 after=%2")
                                    .arg(beforeWheelZoom)
                                    .arg(readerView->property("zoomScale").toReal())));

        // Standard mouse Ctrl+wheel zoom out (angleDelta only).
        const qreal beforeMouseWheel = readerView->property("zoomScale").toReal();
        QWheelEvent mouseWheelEv(readerCenter, readerCenter, QPoint(0, 0), QPoint(0, -120),
                                 Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false,
                                 Qt::MouseEventNotSynthesized, QPointingDevice::primaryPointingDevice());
        QCoreApplication::sendEvent(window, &mouseWheelEv);
        QTRY_VERIFY2(readerView->property("zoomScale").toReal() < beforeMouseWheel - 0.05,
                     qPrintable(QString("Mouse Ctrl+wheel did not zoom out: before=%1 after=%2")
                                    .arg(beforeMouseWheel)
                                    .arg(readerView->property("zoomScale").toReal())));
        QTRY_VERIFY_WITH_TIMEOUT(
            qFuzzyCompare(readerView->property("settledZoomScale").toReal(), readerView->property("zoomScale").toReal()),
            1000);

        // Zoom in far enough to overflow horizontally and verify 2D trackpad panning!
        sendPinch(&touchpad, 0.8);
        QTRY_VERIFY(readerView->property("canPanHorizontally").toBool());
        QTRY_VERIFY(readerList->property("contentWidth").toReal() > readerList->width() + 100);

        // Pure horizontal two-finger trackpad scroll pans contentX left and right cleanly.
        const qreal panMul = readerView->property("trackpadPanMultiplier").toReal();
        QVERIFY(panMul >= 2.0);
        const qreal startX = readerList->property("contentX").toReal();
        QWheelEvent horizRightEv(readerCenter, readerCenter, QPoint(-30, 0), QPoint(-30, 0),
                                 Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false,
                                 Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &horizRightEv);
        QTRY_VERIFY2(qAbs(readerList->property("contentX").toReal() - (startX + 30.0 * panMul)) < 2.0,
                     qPrintable(QString("Horizontal pan right failed: start=%1 now=%2")
                                    .arg(startX)
                                    .arg(readerList->property("contentX").toReal())));

        QWheelEvent horizLeftEv(readerCenter, readerCenter, QPoint(20, 0), QPoint(20, 0),
                                Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false,
                                Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &horizLeftEv);
        QTRY_VERIFY2(qAbs(readerList->property("contentX").toReal() - (startX + 10.0 * panMul)) < 2.0,
                     qPrintable(QString("Horizontal pan left failed: start=%1 now=%2")
                                    .arg(startX)
                                    .arg(readerList->property("contentX").toReal())));

        // Pure vertical two-finger trackpad scroll pans contentY briskly.
        const qreal startY = readerList->property("contentY").toReal();
        QWheelEvent vertDownEv(readerCenter, readerCenter, QPoint(0, -40), QPoint(0, -40),
                               Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false,
                               Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &vertDownEv);
        QTRY_VERIFY2(qAbs(readerList->property("contentY").toReal() - (startY + 40.0 * panMul)) < 2.0,
                     qPrintable(QString("Vertical pan failed: start=%1 now=%2")
                                    .arg(startY)
                                    .arg(readerList->property("contentY").toReal())));

        // Simultaneous diagonal two-finger trackpad scroll pans BOTH X and Y in one event.
        const qreal diagStartX = readerList->property("contentX").toReal();
        const qreal diagStartY = readerList->property("contentY").toReal();
        QWheelEvent diagEv(readerCenter, readerCenter, QPoint(-20, -25), QPoint(-20, -25),
                           Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false,
                           Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &diagEv);
        QTRY_VERIFY2(qAbs(readerList->property("contentX").toReal() - (diagStartX + 20.0 * panMul)) < 2.0,
                     qPrintable(QString("Diagonal X pan failed: start=%1 now=%2")
                                    .arg(diagStartX)
                                    .arg(readerList->property("contentX").toReal())));
        QTRY_VERIFY2(qAbs(readerList->property("contentY").toReal() - (diagStartY + 25.0 * panMul)) < 2.0,
                     qPrintable(QString("Diagonal Y pan failed: start=%1 now=%2")
                                    .arg(diagStartY)
                                    .arg(readerList->property("contentY").toReal())));

        // Shift+Wheel pans horizontally on standard vertical scroll wheels.
        const qreal shiftStartX = readerList->property("contentX").toReal();
        QWheelEvent shiftWheelEv(readerCenter, readerCenter, QPoint(0, -25), QPoint(0, -25),
                                 Qt::NoButton, Qt::ShiftModifier, Qt::ScrollUpdate, false,
                                 Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &shiftWheelEv);
        QTRY_VERIFY2(qAbs(readerList->property("contentX").toReal() - (shiftStartX + 25.0 * panMul)) < 2.0,
                     qPrintable(QString("Shift+Wheel horizontal pan failed: start=%1 now=%2")
                                    .arg(shiftStartX)
                                    .arg(readerList->property("contentX").toReal())));

        // Right/Left arrow keys pan horizontally while zoomed in instead of jumping pages.
        const qreal arrowStartX = readerList->property("contentX").toReal();
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_VERIFY(readerList->property("contentX").toReal() < arrowStartX - 50.0);
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_VERIFY(qAbs(readerList->property("contentX").toReal() - arrowStartX) < 5.0);

        // 0 resets zoom back to 100% Fit Width and clears horizontal offset.
        QTest::keyClick(window, Qt::Key_0);
        QTRY_COMPARE(readerView->property("effectiveZoomPercent").toInt(), 100);
        QTRY_COMPARE(readerList->property("contentX").toReal(), 0.0);
        QVERIFY(!readerView->property("canPanHorizontally").toBool());

        // S toggles Sign & Fill mode; placing text/date/check updates overlays cleanly.
        auto *signBar = item(window->contentItem(), "signBar");
        QVERIFY(signBar);
        QTest::keyClick(window, Qt::Key_S);
        QTRY_VERIFY(backend.signMode() && signBar->isVisible());
        QVERIFY(backend.placeText(0, 0.5, 0.75, "Demo note") > 0);
        QVERIFY(backend.placeCheck(0, 0.2, 0.75) > 0);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!backend.dirty());
        backend.setSignMode(false);

        // Tab switches cleanly from Read mode into Pages organizer grid.
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(!backend.readMode());
        auto *grid = item(window->contentItem(), "pageGrid");
        QVERIFY(grid);
        QTRY_VERIFY(grid->isVisible());

        // Trackpad pinch also scales page thumbnails in Pages mode.
        const int beforeTileW = window->property("tileWidth").toInt();
        const QPointF gridCenter = grid->mapToScene(QPointF(grid->width() * 0.5, grid->height() * 0.5));
        QNativeGestureEvent gridBegin(Qt::BeginNativeGesture, &touchpad, 2, gridCenter, gridCenter, gridCenter, 0.0, {});
        QCoreApplication::sendEvent(window, &gridBegin);
        QNativeGestureEvent gridZoom(Qt::ZoomNativeGesture, &touchpad, 2, gridCenter, gridCenter, gridCenter, 0.25, {});
        QCoreApplication::sendEvent(window, &gridZoom);
        QNativeGestureEvent gridEnd(Qt::EndNativeGesture, &touchpad, 2, gridCenter, gridCenter, gridCenter, 0.0, {});
        QCoreApplication::sendEvent(window, &gridEnd);
        QTRY_VERIFY(window->property("tileWidth").toInt() > beforeTileW + 20);
        QTest::keyClick(window, Qt::Key_0);
        QTRY_COMPARE(window->property("tileWidth").toInt(), 210);

        // Rotate with R, check dirty & rotation.
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(backend.currentRotation(), 90);
        QVERIFY(backend.dirty());

        // Space in Pages mode switches back to Read mode; Escape returns to Pages.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(backend.readMode());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!backend.readMode());

        // Compress dialog opens on C and closes on Escape.
        auto *compressDlg = window->findChild<QObject *>("compressDialog");
        QVERIFY(compressDlg);
        QTest::keyClick(window, Qt::Key_C);
        QTRY_VERIFY(compressDlg->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!compressDlg->property("visible").toBool());

        // Split dialog opens on Shift+S and closes on Escape.
        auto *splitDlg = window->findChild<QObject *>("splitDialog");
        QVERIFY(splitDlg);
        QTest::keyClick(window, Qt::Key_S, Qt::ShiftModifier);
        QTRY_VERIFY(splitDlg->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!splitDlg->property("visible").toBool());

        // Help popup opens on ? and closes on Escape.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Quitting while dirty asks first; Escape keeps work open.
        auto *confirm = window->findChild<QObject *>("confirmDialog");
        QVERIFY(confirm);
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_VERIFY(confirm->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!confirm->property("visible").toBool());

        // Undo returns the document to clean state.
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.currentRotation(), 0);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(SheafTests)
#include "sheaf_tests.moc"
