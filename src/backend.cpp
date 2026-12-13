#include "backend.h"

#include <QClipboard>
#include <QDate>
#include <QDir>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaObject>
#include <QSet>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <memory>

#include "filepicker.h"
#include "pageprovider.h"

namespace {

constexpr int MaxUndoSteps = 100;

QString formatLocalizedBytes(qint64 bytes) {
    const QLocale loc;
    if (bytes < 1024)
        return QString("%1 B").arg(loc.toString(bytes));
    const double kb = bytes / 1024.0;
    if (kb < 1024.0)
        return QString("%1 KB").arg(loc.toString(kb, 'f', kb < 10.0 ? 1 : 0));
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return QString("%1 MB").arg(loc.toString(mb, 'f', mb < 10.0 ? 2 : 1));
    return QString("%1 GB").arg(loc.toString(mb / 1024.0, 'f', 2));
}

QString ensurePdfExtension(const QString &path) {
    if (path.isEmpty())
        return path;
    if (path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        return path;
    return path + QStringLiteral(".pdf");
}

} // namespace

Backend::Backend(FilePicker *picker, PageProvider *provider, SignatureLibrary *signatures, QObject *parent)
    : QObject(parent),
      m_picker(picker),
      m_provider(provider),
      m_signatures(signatures ? signatures : new SignatureLibrary({}, true, this)),
      m_ghostscriptAvailable(!QStandardPaths::findExecutable(QStringLiteral("gs")).isEmpty()) {
    connect(&m_model, &PageModel::selectionChanged, this, &Backend::selectionChanged);
    connect(&m_model, &PageModel::countChanged, this, &Backend::stateChanged);

    m_activeSignatureName = m_signatures->firstSignatureName();
    connect(m_signatures, &SignatureLibrary::changed, this, [this] {
        if (m_activeSignatureName.isEmpty() || m_signatures->image(m_activeSignatureName).isNull()) {
            m_activeSignatureName = m_signatures->firstSignatureName();
            emit signModeChanged();
        }
    });

    if (m_picker) {
        connect(m_picker, &FilePicker::inputsSelected, this, [this](const QList<QUrl> &urls, bool append) {
            QVariantList list;
            list.reserve(urls.size());
            for (const QUrl &u : urls)
                list.append(u);
            openUrls(list, append);
        });
        connect(m_picker, &FilePicker::saveSelected, this, [this](const QUrl &url, const QString &tag) {
            const QString path = ensurePdfExtension(url.toLocalFile());
            if (path.isEmpty())
                return;
            m_lastFolder = QFileInfo(path).absolutePath();
            if (tag == QLatin1String("save")) {
                saveToPath(path, true, m_quitAfterSave);
            } else if (tag == QLatin1String("extract")) {
                extractToPath(path, m_pendingExtractPages);
                m_pendingExtractPages.clear();
            } else if (tag == QLatin1String("compress")) {
                compressToPath(path, m_pendingCompressPreset);
            }
        });
        connect(m_picker, &FilePicker::folderSelected, this, [this](const QUrl &url, const QString &tag) {
            const QString dir = url.toLocalFile();
            if (dir.isEmpty())
                return;
            m_lastFolder = dir;
            if (tag == QLatin1String("split")) {
                splitToDirectory(dir, m_pendingSplit.groups);
                m_pendingSplit.groups.clear();
            }
        });
        connect(m_picker, &FilePicker::imageSelected, this, [this](const QUrl &url, const QString &tag) {
            const QString path = url.toLocalFile();
            if (path.isEmpty() || tag != QLatin1String("import_signature"))
                return;
            QString err;
            const QString targetName = m_pendingImportSigName.trimmed().isEmpty()
                                           ? QFileInfo(path).completeBaseName()
                                           : m_pendingImportSigName.trimmed();
            m_pendingImportSigName.clear();
            if (!m_signatures->importFromFile(targetName, path, 0.28, &err)) {
                setStatusBuilder([err] { return err; }, true);
                return;
            }
            setActiveSignatureName(targetName);
            setStatusBuilder([targetName] { return tr("Imported signature %1").arg(targetName); });
        });
        connect(m_picker, &FilePicker::failed, this, [this](const QString &msg) {
            setStatusBuilder([msg] { return msg; }, true);
        });
    }
}

void Backend::setCurrentIndex(int index) {
    const int clamped = m_model.count() == 0 ? -1 : std::clamp(index, 0, m_model.count() - 1);
    if (clamped == m_currentIndex)
        return;
    m_currentIndex = clamped;
    if (m_currentIndex >= 0)
        m_anchorIndex = m_currentIndex;
    emit currentIndexChanged();
}

void Backend::setReadMode(bool enabled) {
    const bool next = enabled && !empty();
    if (m_readMode == next)
        return;
    m_readMode = next;
    if (!m_readMode && m_signMode) {
        m_signMode = false;
        m_activeStampTool.clear();
        m_selectedStampId = -1;
        emit signModeChanged();
    }
    emit readModeChanged();
    if (m_readMode && m_currentIndex >= 0)
        emit pageJumpRequested(m_currentIndex);
}

void Backend::setSignMode(bool enabled) {
    const bool next = enabled && !empty();
    if (next && !m_readMode)
        setReadMode(true);
    if (m_signMode == next)
        return;
    m_signMode = next;
    if (!m_signMode) {
        m_activeStampTool.clear();
        m_selectedStampId = -1;
    } else if (m_activeSignatureName.isEmpty()) {
        m_activeSignatureName = m_signatures->firstSignatureName();
    }
    emit signModeChanged();
}

void Backend::setActiveSignatureName(const QString &name) {
    if (m_activeSignatureName == name)
        return;
    m_activeSignatureName = name;
    emit signModeChanged();
}

void Backend::setActiveStampTool(const QString &tool) {
    if (m_activeStampTool == tool)
        return;
    m_activeStampTool = tool;
    emit signModeChanged();
}

void Backend::setActiveInkColor(const QString &colorHex) {
    if (m_activeInkColor == colorHex || colorHex.isEmpty())
        return;
    m_activeInkColor = colorHex;
    emit signModeChanged();
}

void Backend::setSelectedStampId(int stampId) {
    if (m_selectedStampId == stampId)
        return;
    m_selectedStampId = stampId;
    emit signModeChanged();
}

bool Backend::dirty() const {
    const auto &cur = m_model.pages();
    if (cur.size() != m_savedPages.size())
        return true;
    for (int i = 0; i < cur.size(); ++i) {
        if (!cur[i].sameContent(m_savedPages[i]))
            return true;
    }
    return false;
}

int Backend::renderGeneration() const {
    return m_provider ? m_provider->generation() : 0;
}

QString Backend::documentName() const {
    if (!m_savedPath.isEmpty())
        return QFileInfo(m_savedPath).fileName();
    if (!m_primarySourcePath.isEmpty())
        return QFileInfo(m_primarySourcePath).fileName();
    return {};
}

qreal Backend::currentWidthPt() const {
    return m_model.effectiveSizePt(m_currentIndex).width();
}

qreal Backend::currentHeightPt() const {
    return m_model.effectiveSizePt(m_currentIndex).height();
}

int Backend::currentSourceId() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_model.count())
        return 0;
    return m_model.pages().at(m_currentIndex).sourceId;
}

int Backend::currentSourcePage() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_model.count())
        return 0;
    return m_model.pages().at(m_currentIndex).sourcePage;
}

int Backend::currentRotation() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_model.count())
        return 0;
    return pdfops::normalizeRotation(m_model.pages().at(m_currentIndex).extraRotation);
}

QString Backend::currentSourceName() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_model.count())
        return {};
    return m_model.pages().at(m_currentIndex).sourceName;
}

void Backend::openFilesDialog() {
    if (m_busy || !m_picker)
        return;
    m_picker->openInputs(false, suggestedFolder());
}

void Backend::addFilesDialog() {
    if (m_busy || !m_picker)
        return;
    m_picker->openInputs(true, suggestedFolder());
}

bool Backend::openUrls(const QVariantList &urls, bool append, int insertAt) {
    QStringList paths;
    paths.reserve(urls.size());
    for (const QVariant &v : urls) {
        if (v.typeId() == QMetaType::QUrl) {
            const QUrl u = v.toUrl();
            paths.append(u.isLocalFile() ? u.toLocalFile() : u.toString());
        } else {
            const QString s = v.toString();
            const QUrl u(s);
            paths.append(u.isLocalFile() ? u.toLocalFile() : s);
        }
    }
    return openPaths(paths, append, insertAt);
}

bool Backend::openPaths(const QStringList &paths, bool append, int insertAt) {
    if (m_busy || paths.isEmpty())
        return false;

    QList<pdfops::SourceInfo> loaded;
    QString firstError;
    for (const QString &raw : paths) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty())
            continue;
        QString err;
        auto info = pdfops::inspectFile(trimmed, &err);
        if (!info) {
            if (firstError.isEmpty())
                firstError = err;
            continue;
        }
        loaded.append(std::move(*info));
    }

    if (loaded.isEmpty()) {
        if (!firstError.isEmpty())
            setStatusBuilder([firstError] { return firstError; }, true);
        return false;
    }

    const bool replacing = !append || m_model.count() == 0;
    if (replacing) {
        m_undoStack.clear();
        m_redoStack.clear();
        m_savedPath.clear();
        m_sourceSizes.clear();
        m_sourceOutlines.clear();
        clearSearch();
        if (m_provider)
            m_provider->resetSources();
        m_primarySourcePath = loaded.first().path;
    } else {
        pushUndoSnapshot();
    }

    QList<pdfops::PageSpec> addedPages;
    for (auto &src : loaded) {
        const int srcId = m_provider ? m_provider->registerSource(src.path, src.isImage) : 1;
        m_sourceSizes.insert(src.path, src.fileSize);
        if (!src.outline.isEmpty())
            m_sourceOutlines.insert(src.path, src.outline);
        m_lastFolder = QFileInfo(src.path).absolutePath();
        for (auto &page : src.pages) {
            page.id = m_nextPageId++;
            page.sourceId = srcId;
            addedPages.append(page);
        }
    }

    QList<pdfops::PageSpec> nextPages = replacing ? QList<pdfops::PageSpec>{} : m_model.pages();
    const int pos = (replacing || insertAt < 0 || insertAt > nextPages.size()) ? nextPages.size() : insertAt;
    for (int i = 0; i < addedPages.size(); ++i)
        nextPages.insert(pos + i, addedPages.at(i));

    // Opening a single PDF starts clean in Read mode (like a native viewer);
    // opening multiple files or images starts in Pages mode ready to assemble.
    if (replacing) {
        if (loaded.size() == 1 && !loaded.first().isImage) {
            m_savedPages = nextPages;
        } else {
            m_savedPages.clear();
        }
    }

    const int nextCurrent = replacing ? 0 : pos;
    applyPages(nextPages, nextCurrent, {});
    if (replacing)
        setReadMode(loaded.size() == 1 && !loaded.first().isImage);
    emit renderGenerationChanged();

    const int addedCount = addedPages.size();
    const int fileCount = loaded.size();
    const QString firstName = loaded.first().name;
    if (!firstError.isEmpty()) {
        setStatusBuilder([firstError] { return firstError; }, true);
    } else if (replacing) {
        if (fileCount == 1) {
            setStatusBuilder([firstName, addedCount] {
                return tr("Opened %1 (%Ln pages)", "", addedCount).arg(firstName);
            });
        } else {
            setStatusBuilder([addedCount, fileCount] {
                return tr("Loaded %Ln pages from %1 files", "", addedCount).arg(QLocale().toString(fileCount));
            });
        }
    } else {
        setStatusBuilder([addedCount] {
            return tr("Added %Ln pages", "", addedCount);
        });
    }
    return true;
}

void Backend::clearDocument() {
    if (m_busy)
        return;
    m_undoStack.clear();
    m_redoStack.clear();
    m_savedPages.clear();
    m_primarySourcePath.clear();
    m_savedPath.clear();
    m_sourceSizes.clear();
    m_sourceOutlines.clear();
    clearSearch();
    if (m_provider)
        m_provider->resetSources();
    applyPages({}, -1, {});
    setReadMode(false);
    emit renderGenerationChanged();
    clearStatus();
}

void Backend::jumpToPage(int index) {
    if (m_model.count() == 0)
        return;
    const int clamped = std::clamp(index, 0, m_model.count() - 1);
    setCurrentIndex(clamped);
    emit pageJumpRequested(clamped);
}

void Backend::startSearch(const QString &query) {
    const QString trimmed = query.trimmed();
    ++m_searchGeneration;
    m_searchQuery = trimmed;
    m_searchHits.clear();
    m_currentMatchIndex = -1;
    m_matchRectsByPage.clear();

    if (trimmed.isEmpty() || m_model.count() == 0) {
        m_searching = false;
        emit searchChanged();
        return;
    }

    m_searching = true;
    emit searchChanged();

    const int gen = m_searchGeneration;
    const QList<pdfops::PageSpec> snapshot = m_model.pages();
    QThread *worker = QThread::create([this, gen, snapshot, trimmed]() {
        QList<pdfops::SearchHit> hits = pdfops::searchPages(snapshot, trimmed);
        QMetaObject::invokeMethod(
            this,
            [this, gen, hits = std::move(hits)]() mutable {
                if (gen != m_searchGeneration)
                    return;
                m_searching = false;
                m_searchHits = std::move(hits);
                m_currentMatchIndex = m_searchHits.isEmpty() ? -1 : 0;
                rebuildMatchRectMap();
                emit searchChanged();
                if (m_currentMatchIndex >= 0)
                    focusActiveMatch();
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void Backend::clearSearch() {
    ++m_searchGeneration;
    const bool had = !m_searchQuery.isEmpty() || m_searching || !m_searchHits.isEmpty();
    m_searchQuery.clear();
    m_searching = false;
    m_searchHits.clear();
    m_currentMatchIndex = -1;
    m_matchRectsByPage.clear();
    if (had)
        emit searchChanged();
}

void Backend::nextMatch() {
    if (m_searchHits.isEmpty())
        return;
    m_currentMatchIndex = (m_currentMatchIndex + 1) % m_searchHits.size();
    rebuildMatchRectMap();
    emit searchChanged();
    focusActiveMatch();
}

void Backend::previousMatch() {
    if (m_searchHits.isEmpty())
        return;
    m_currentMatchIndex = (m_currentMatchIndex - 1 + m_searchHits.size()) % m_searchHits.size();
    rebuildMatchRectMap();
    emit searchChanged();
    focusActiveMatch();
}

QString Backend::extractRegionText(int pageIndex, qreal nx, qreal ny, qreal nw, qreal nh) const {
    if (pageIndex < 0 || pageIndex >= m_model.count())
        return {};
    const QRectF region = (nw > 0.0 && nh > 0.0) ? QRectF(nx, ny, nw, nh) : QRectF();
    return pdfops::extractPageText(m_model.pages().at(pageIndex), region);
}

bool Backend::copyTextRegion(int pageIndex, qreal nx, qreal ny, qreal nw, qreal nh) {
    const QString text = extractRegionText(pageIndex, nx, ny, nw, nh);
    if (text.isEmpty()) {
        setStatusBuilder([] { return tr("No selectable text in selection"); });
        return false;
    }
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(text);
    setStatusBuilder([] { return tr("Copied selected text"); });
    return true;
}

bool Backend::copyCurrentPageText() {
    if (m_currentIndex < 0 || m_currentIndex >= m_model.count())
        return false;
    const QString text = extractRegionText(m_currentIndex, 0, 0, 0, 0);
    if (text.isEmpty()) {
        setStatusBuilder([] { return tr("No selectable text on this page"); });
        return false;
    }
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(text);
    setStatusBuilder([] { return tr("Copied page text"); });
    return true;
}

int Backend::placeSignature(int pageIndex, qreal centerX, qreal centerY) {
    if (m_busy || empty())
        return -1;
    const int idx = (pageIndex >= 0 && pageIndex < m_model.count()) ? pageIndex : std::max(0, m_currentIndex);
    const QString sigName = !m_activeSignatureName.isEmpty() ? m_activeSignatureName : m_signatures->firstSignatureName();
    if (sigName.isEmpty() || m_signatures->image(sigName).isNull()) {
        setStatusBuilder([] { return tr("Create or import a signature first."); }, true);
        return -1;
    }

    const QSizeF pagePt = m_model.effectiveSizePt(idx);
    const qreal pageAspect = pagePt.height() > 0 ? (pagePt.width() / pagePt.height()) : (612.0 / 792.0);
    const qreal sigAspect = m_signatures->aspect(sigName);
    const qreal w = 0.26;
    const qreal h = std::clamp((w * pageAspect) / std::max<qreal>(0.4, sigAspect), 0.035, 0.22);
    const qreal cx = (centerX >= 0.0 && centerX <= 1.0) ? centerX : 0.50;
    const qreal cy = (centerY >= 0.0 && centerY <= 1.0) ? centerY : 0.76;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    pdfops::PageStamp st;
    st.id = m_nextStampId++;
    st.kind = QStringLiteral("signature");
    st.signatureName = sigName;
    st.w = w;
    st.h = h;
    st.x = std::clamp(cx - w * 0.5, 0.01, 1.0 - w - 0.01);
    st.y = std::clamp(cy - h * 0.5, 0.01, 1.0 - h - 0.01);
    st.colorHex = m_activeInkColor;
    next[idx].stamps.append(st);

    applyPages(next, idx, {});
    m_selectedStampId = st.id;
    m_activeStampTool.clear();
    emit signModeChanged();
    setStatusBuilder([sigName] { return tr("Placed signature %1").arg(sigName); });
    return st.id;
}

int Backend::placeText(int pageIndex, qreal centerX, qreal centerY, const QString &initialText) {
    if (m_busy || empty())
        return -1;
    const int idx = (pageIndex >= 0 && pageIndex < m_model.count()) ? pageIndex : std::max(0, m_currentIndex);
    const qreal w = 0.28;
    const qreal h = 0.045;
    const qreal cx = (centerX >= 0.0 && centerX <= 1.0) ? centerX : 0.50;
    const qreal cy = (centerY >= 0.0 && centerY <= 1.0) ? centerY : 0.50;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    pdfops::PageStamp st;
    st.id = m_nextStampId++;
    st.kind = QStringLiteral("text");
    st.text = initialText.isEmpty() ? tr("Text") : initialText;
    st.w = w;
    st.h = h;
    st.x = std::clamp(cx - w * 0.5, 0.01, 1.0 - w - 0.01);
    st.y = std::clamp(cy - h * 0.5, 0.01, 1.0 - h - 0.01);
    st.fontSizePt = 13.0;
    st.colorHex = m_activeInkColor;
    next[idx].stamps.append(st);

    applyPages(next, idx, {});
    m_selectedStampId = st.id;
    m_activeStampTool.clear();
    emit signModeChanged();
    return st.id;
}

int Backend::placeDate(int pageIndex, qreal centerX, qreal centerY) {
    return placeText(pageIndex, centerX, centerY, QDate::currentDate().toString(Qt::ISODate));
}

int Backend::placeCheck(int pageIndex, qreal centerX, qreal centerY) {
    if (m_busy || empty())
        return -1;
    const int idx = (pageIndex >= 0 && pageIndex < m_model.count()) ? pageIndex : std::max(0, m_currentIndex);
    const QSizeF pagePt = m_model.effectiveSizePt(idx);
    const qreal pageAspect = pagePt.height() > 0 ? (pagePt.width() / pagePt.height()) : (612.0 / 792.0);
    const qreal w = 0.036;
    const qreal h = std::clamp(w * pageAspect, 0.022, 0.08);
    const qreal cx = (centerX >= 0.0 && centerX <= 1.0) ? centerX : 0.50;
    const qreal cy = (centerY >= 0.0 && centerY <= 1.0) ? centerY : 0.50;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    pdfops::PageStamp st;
    st.id = m_nextStampId++;
    st.kind = QStringLiteral("check");
    st.w = w;
    st.h = h;
    st.x = std::clamp(cx - w * 0.5, 0.01, 1.0 - w - 0.01);
    st.y = std::clamp(cy - h * 0.5, 0.01, 1.0 - h - 0.01);
    st.colorHex = m_activeInkColor;
    next[idx].stamps.append(st);

    applyPages(next, idx, {});
    m_selectedStampId = st.id;
    m_activeStampTool.clear();
    emit signModeChanged();
    return st.id;
}

int Backend::placeActiveToolAt(int pageIndex, qreal centerX, qreal centerY) {
    if (m_activeStampTool == QLatin1String("signature"))
        return placeSignature(pageIndex, centerX, centerY);
    if (m_activeStampTool == QLatin1String("text"))
        return placeText(pageIndex, centerX, centerY);
    if (m_activeStampTool == QLatin1String("date"))
        return placeDate(pageIndex, centerX, centerY);
    if (m_activeStampTool == QLatin1String("check"))
        return placeCheck(pageIndex, centerX, centerY);
    return -1;
}

void Backend::moveStamp(int pageIndex, int stampId, qreal newX, qreal newY) {
    if (m_busy || pageIndex < 0 || pageIndex >= m_model.count())
        return;
    QList<pdfops::PageSpec> next = m_model.pages();
    auto &stamps = next[pageIndex].stamps;
    for (auto &st : stamps) {
        if (st.id == stampId) {
            const qreal clampedX = std::clamp(newX, 0.0, std::max<qreal>(0.0, 1.0 - st.w));
            const qreal clampedY = std::clamp(newY, 0.0, std::max<qreal>(0.0, 1.0 - st.h));
            if (qFuzzyCompare(1.0 + st.x, 1.0 + clampedX) && qFuzzyCompare(1.0 + st.y, 1.0 + clampedY))
                return;
            pushUndoSnapshot();
            st.x = clampedX;
            st.y = clampedY;
            applyPages(next, pageIndex, {});
            return;
        }
    }
}

void Backend::resizeStamp(int pageIndex, int stampId, qreal newW, qreal newH, qreal newFontSizePt) {
    if (m_busy || pageIndex < 0 || pageIndex >= m_model.count())
        return;
    QList<pdfops::PageSpec> next = m_model.pages();
    auto &stamps = next[pageIndex].stamps;
    for (auto &st : stamps) {
        if (st.id == stampId) {
            const qreal w = std::clamp(newW, 0.02, 1.0 - st.x);
            const qreal h = std::clamp(newH, 0.02, 1.0 - st.y);
            pushUndoSnapshot();
            st.w = w;
            st.h = h;
            if (newFontSizePt >= 6.0)
                st.fontSizePt = std::clamp(newFontSizePt, 6.0, 72.0);
            applyPages(next, pageIndex, {});
            return;
        }
    }
}

void Backend::updateStampText(int pageIndex, int stampId, const QString &text) {
    if (m_busy || pageIndex < 0 || pageIndex >= m_model.count())
        return;
    QList<pdfops::PageSpec> next = m_model.pages();
    auto &stamps = next[pageIndex].stamps;
    for (auto &st : stamps) {
        if (st.id == stampId) {
            if (st.text == text)
                return;
            pushUndoSnapshot();
            st.text = text;
            applyPages(next, pageIndex, {});
            return;
        }
    }
}

void Backend::removeStamp(int pageIndex, int stampId) {
    if (m_busy || pageIndex < 0 || pageIndex >= m_model.count())
        return;
    QList<pdfops::PageSpec> next = m_model.pages();
    auto &stamps = next[pageIndex].stamps;
    for (int i = 0; i < stamps.size(); ++i) {
        if (stamps[i].id == stampId) {
            pushUndoSnapshot();
            stamps.removeAt(i);
            if (m_selectedStampId == stampId) {
                m_selectedStampId = -1;
                emit signModeChanged();
            }
            applyPages(next, pageIndex, {});
            return;
        }
    }
}

void Backend::deleteSelectedStamp() {
    if (m_selectedStampId < 0)
        return;
    const auto &cur = m_model.pages();
    for (int p = 0; p < cur.size(); ++p) {
        for (const auto &st : cur[p].stamps) {
            if (st.id == m_selectedStampId) {
                removeStamp(p, m_selectedStampId);
                return;
            }
        }
    }
}

bool Backend::saveDrawnSignature(const QString &name, QObject *padObject) {
    auto *pad = qobject_cast<SignaturePad *>(padObject);
    if (!pad || pad->empty()) {
        setStatusBuilder([] { return tr("Draw a signature before saving."); }, true);
        return false;
    }
    QString err;
    const QString clean = name.trimmed().isEmpty() ? tr("Signature") : name.trimmed();
    if (!m_signatures->saveImage(clean, pad->renderImage(), &err)) {
        setStatusBuilder([err] { return err; }, true);
        return false;
    }
    setActiveSignatureName(clean);
    setStatusBuilder([clean] { return tr("Saved signature %1").arg(clean); });
    return true;
}

bool Backend::saveTypedSignature(const QString &name, const QString &text, const QString &colorHex) {
    QString err;
    const QString clean = name.trimmed().isEmpty() ? text.trimmed() : name.trimmed();
    if (!m_signatures->createTyped(clean, text, QColor(colorHex), &err)) {
        setStatusBuilder([err] { return err; }, true);
        return false;
    }
    setActiveSignatureName(clean);
    setStatusBuilder([clean] { return tr("Saved signature %1").arg(clean); });
    return true;
}

void Backend::requestImportSignatureImage(const QString &name) {
    if (!m_picker)
        return;
    m_pendingImportSigName = name.trimmed();
    m_picker->openImage(tr("Import Signature Image"), suggestedFolder(), QStringLiteral("import_signature"));
}

void Backend::rotateSelected(int deltaDegrees) {
    if (m_busy)
        return;
    const QList<int> targets = m_readMode
                                   ? (m_currentIndex >= 0 ? QList<int>{m_currentIndex} : QList<int>{})
                                   : m_model.targetIndices(m_currentIndex);
    if (targets.isEmpty())
        return;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    for (int idx : targets) {
        next[idx].extraRotation = pdfops::normalizeRotation(next[idx].extraRotation + deltaDegrees);
        for (auto &st : next[idx].stamps) {
            const QRectF r = pdfops::rotateNormalizedRect({st.x, st.y, st.w, st.h}, deltaDegrees);
            st.x = r.x();
            st.y = r.y();
            st.w = r.width();
            st.h = r.height();
        }
    }

    QSet<int> keepSel;
    for (int idx : m_model.selectedIndices())
        keepSel.insert(next[idx].id);
    applyPages(next, m_currentIndex, keepSel);

    const int count = targets.size();
    setStatusBuilder([count] { return tr("Rotated %Ln pages", "", count); });
}

void Backend::rotateAt(int index, int deltaDegrees) {
    if (m_busy || index < 0 || index >= m_model.count())
        return;
    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    next[index].extraRotation = pdfops::normalizeRotation(next[index].extraRotation + deltaDegrees);
    for (auto &st : next[index].stamps) {
        const QRectF r = pdfops::rotateNormalizedRect({st.x, st.y, st.w, st.h}, deltaDegrees);
        st.x = r.x();
        st.y = r.y();
        st.w = r.width();
        st.h = r.height();
    }
    QSet<int> keepSel;
    for (int idx : m_model.selectedIndices())
        keepSel.insert(next[idx].id);
    applyPages(next, index, keepSel);
}

void Backend::deleteSelected() {
    if (m_busy)
        return;
    const QList<int> targets = m_model.targetIndices(m_currentIndex);
    if (targets.isEmpty())
        return;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    for (int i = targets.size() - 1; i >= 0; --i)
        next.removeAt(targets[i]);

    const int nextCur = next.isEmpty() ? -1 : std::min(targets.first(), static_cast<int>(next.size()) - 1);
    applyPages(next, nextCur, {});

    const int count = targets.size();
    setStatusBuilder([count] { return tr("Removed %Ln pages", "", count); });
}

void Backend::deleteAt(int index) {
    if (m_busy || index < 0 || index >= m_model.count())
        return;
    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    const int removedId = next[index].id;
    next.removeAt(index);

    QSet<int> keepSel;
    for (int idx : m_model.selectedIndices()) {
        const int id = m_model.pages().at(idx).id;
        if (id != removedId)
            keepSel.insert(id);
    }
    const int nextCur = next.isEmpty() ? -1 : std::min(index, static_cast<int>(next.size()) - 1);
    applyPages(next, nextCur, keepSel);
    setStatusBuilder([] { return tr("Removed %Ln pages", "", 1); });
}

void Backend::duplicateSelected() {
    if (m_busy)
        return;
    const QList<int> targets = m_model.targetIndices(m_currentIndex);
    if (targets.isEmpty())
        return;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    QSet<int> newSel;
    int firstNewIndex = -1;
    for (int i = targets.size() - 1; i >= 0; --i) {
        const int idx = targets[i];
        pdfops::PageSpec copy = next.at(idx);
        copy.id = m_nextPageId++;
        next.insert(idx + 1, copy);
        newSel.insert(copy.id);
        firstNewIndex = idx + 1;
    }

    applyPages(next, firstNewIndex, m_model.selectedCount() > 0 ? newSel : QSet<int>{});
    const int count = targets.size();
    setStatusBuilder([count] { return tr("Duplicated %Ln pages", "", count); });
}

void Backend::movePage(int fromIndex, int toIndex) {
    if (m_busy || fromIndex < 0 || fromIndex >= m_model.count() || toIndex < 0 || toIndex >= m_model.count()
        || fromIndex == toIndex) {
        return;
    }

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    const pdfops::PageSpec moved = next.takeAt(fromIndex);
    next.insert(toIndex, moved);

    QSet<int> keepSel;
    for (int idx : m_model.selectedIndices())
        keepSel.insert(m_model.pages().at(idx).id);
    applyPages(next, toIndex, keepSel);
}

void Backend::moveSelectedBy(int delta) {
    if (m_busy || delta == 0 || m_model.count() < 2)
        return;
    const QList<int> targets = m_model.targetIndices(m_currentIndex);
    if (targets.isEmpty())
        return;

    if (delta < 0 && targets.first() == 0)
        return;
    if (delta > 0 && targets.last() == m_model.count() - 1)
        return;

    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    QSet<int> keepSel;
    for (int idx : m_model.selectedIndices())
        keepSel.insert(next[idx].id);

    if (delta < 0) {
        for (int idx : targets)
            next.swapItemsAt(idx, idx - 1);
    } else {
        for (int i = targets.size() - 1; i >= 0; --i)
            next.swapItemsAt(targets[i], targets[i] + 1);
    }

    const int nextCur = std::clamp(m_currentIndex + (delta < 0 ? -1 : 1), 0, static_cast<int>(next.size()) - 1);
    applyPages(next, nextCur, keepSel);
}

void Backend::reverseOrder() {
    if (m_busy || m_model.count() < 2)
        return;
    pushUndoSnapshot();
    QList<pdfops::PageSpec> next = m_model.pages();
    std::reverse(next.begin(), next.end());
    QSet<int> keepSel;
    for (int idx : m_model.selectedIndices())
        keepSel.insert(m_model.pages().at(idx).id);
    const int nextCur = m_currentIndex >= 0 ? static_cast<int>(next.size()) - 1 - m_currentIndex : 0;
    applyPages(next, nextCur, keepSel);
    setStatusBuilder([] { return tr("Reversed page order"); });
}

void Backend::toggleSelect(int index) {
    if (index < 0 || index >= m_model.count())
        return;
    setCurrentIndex(index);
    m_model.toggleSelectedIndex(index);
}

void Backend::selectRangeTo(int index) {
    if (index < 0 || index >= m_model.count())
        return;
    const int anchor = (m_anchorIndex >= 0 && m_anchorIndex < m_model.count()) ? m_anchorIndex : index;
    m_model.selectRange(anchor, index);
    m_currentIndex = index;
    emit currentIndexChanged();
}

void Backend::selectAll() {
    m_model.selectAll();
}

void Backend::clearSelection() {
    m_model.clearSelection();
}

void Backend::undo() {
    if (m_busy || m_undoStack.isEmpty())
        return;
    m_redoStack.append(captureSnapshot());
    const Snapshot prev = m_undoStack.takeLast();
    applyPages(prev.pages, prev.currentIndex, prev.selectedIds);
    setStatusBuilder([] { return tr("Undid last change"); });
}

void Backend::redo() {
    if (m_busy || m_redoStack.isEmpty())
        return;
    m_undoStack.append(captureSnapshot());
    const Snapshot next = m_redoStack.takeLast();
    applyPages(next.pages, next.currentIndex, next.selectedIds);
    setStatusBuilder([] { return tr("Redid change"); });
}

void Backend::requestSave(bool quitAfter) {
    if (m_busy || empty())
        return;
    // Never silently overwrite an original opened file: only direct-save once
    // the user has already picked a destination path in this session.
    if (!m_savedPath.isEmpty()) {
        saveToPath(m_savedPath, true, quitAfter);
        return;
    }
    requestSaveAs(quitAfter);
}

void Backend::requestSaveAs(bool quitAfter) {
    if (m_busy || empty() || !m_picker)
        return;
    m_quitAfterSave = quitAfter;
    m_picker->savePdf(suggestedSaveUrl(QStringLiteral("edited")), tr("Save PDF"), tr("Save"), QStringLiteral("save"));
}

void Backend::requestExtractSelected() {
    if (m_busy || empty() || !m_picker)
        return;
    const QList<int> targets = m_model.targetIndices(m_currentIndex);
    if (targets.isEmpty())
        return;
    m_pendingExtractPages.clear();
    for (int idx : targets)
        m_pendingExtractPages.append(m_model.pages().at(idx));
    m_picker->savePdf(suggestedSaveUrl(QStringLiteral("extract")), tr("Extract Pages"), tr("Extract"),
                      QStringLiteral("extract"));
}

void Backend::requestCompress(const QString &preset) {
    if (m_busy || empty() || !m_picker)
        return;
    if (!m_ghostscriptAvailable) {
        setStatusBuilder([] { return tr("Ghostscript (gs) is required to compress PDFs."); }, true);
        return;
    }
    if (!pdfops::isValidPreset(preset)) {
        setStatusBuilder([] { return tr("Choose a valid compression preset."); }, true);
        return;
    }
    m_pendingCompressPreset = preset;
    m_picker->savePdf(suggestedSaveUrl(QStringLiteral("compressed")), tr("Save Compressed PDF"), tr("Compress"),
                      QStringLiteral("compress"));
}

std::optional<QList<QList<int>>> Backend::buildSplitGroups(const QString &mode, int everyN,
                                                           const QString &rangesSpec, QString *error) const {
    const int n = m_model.count();
    if (n == 0) {
        if (error)
            *error = tr("Open a PDF before splitting.");
        return std::nullopt;
    }

    QList<QList<int>> groups;
    if (mode == QLatin1String("each_page")) {
        for (int i = 0; i < n; ++i)
            groups.append(QList<int>{i});
        return groups;
    }

    if (mode == QLatin1String("after_current")) {
        if (n < 2) {
            if (error)
                *error = tr("Need at least 2 pages to split in half.");
            return std::nullopt;
        }
        const int cut = (m_currentIndex >= 0 && m_currentIndex < n - 1) ? (m_currentIndex + 1) : (n / 2);
        QList<int> left, right;
        for (int i = 0; i < cut; ++i)
            left.append(i);
        for (int i = cut; i < n; ++i)
            right.append(i);
        groups.append(left);
        groups.append(right);
        return groups;
    }

    if (mode == QLatin1String("every_n")) {
        if (everyN < 1) {
            if (error)
                *error = tr("Pages per file must be at least 1.");
            return std::nullopt;
        }
        for (int start = 0; start < n; start += everyN) {
            QList<int> chunk;
            for (int i = start; i < std::min(n, start + everyN); ++i)
                chunk.append(i);
            groups.append(chunk);
        }
        return groups;
    }

    if (mode == QLatin1String("ranges")) {
        QString parseErr;
        auto parsed = pdfops::parseSplitRanges(rangesSpec, n, &parseErr);
        if (!parsed) {
            if (error)
                *error = parseErr;
            return std::nullopt;
        }
        return parsed;
    }

    if (error)
        *error = tr("Unknown split mode.");
    return std::nullopt;
}

QString Backend::validateSplit(const QString &mode, int everyN, const QString &rangesSpec) const {
    QString err;
    buildSplitGroups(mode, everyN, rangesSpec, &err);
    return err;
}

bool Backend::requestSplit(const QString &mode, int everyN, const QString &rangesSpec) {
    if (m_busy || empty())
        return false;
    QString err;
    auto groups = buildSplitGroups(mode, everyN, rangesSpec, &err);
    if (!groups) {
        setStatusBuilder([err] { return err; }, true);
        return false;
    }
    if (!m_picker)
        return false;
    m_pendingSplit.groups = *groups;
    m_picker->chooseFolder(tr("Choose Folder for Split PDFs"), suggestedFolder(), QStringLiteral("split"));
    return true;
}

void Backend::saveToPath(const QString &path, bool updateWorkspaceTarget, bool quitAfter) {
    if (m_busy || empty() || path.isEmpty())
        return;

    const QList<pdfops::PageSpec> pagesCopy = resolveStampImages(m_model.pages());
    const QString fileName = QFileInfo(path).fileName();
    setBusyBuilder(true, [fileName] { return tr("Saving %1…").arg(fileName); });

    auto locker = std::make_shared<QEventLoopLocker>();
    QThread *worker = QThread::create([this, pagesCopy, path, updateWorkspaceTarget, quitAfter, locker]() {
        QString err;
        const bool ok = pdfops::writePdf(pagesCopy, path, &err);
        const qint64 bytes = ok ? QFileInfo(path).size() : 0;
        QMetaObject::invokeMethod(
            this,
            [this, ok, err, path, bytes, updateWorkspaceTarget, quitAfter, locker]() {
                Q_UNUSED(locker);
                setBusyBuilder(false);
                m_quitAfterSave = false;
                if (!ok) {
                    setStatusBuilder([err] { return err; }, true);
                    return;
                }
                if (updateWorkspaceTarget)
                    adoptSavedFile(path);

                const QString savedName = QFileInfo(path).fileName();
                setStatusBuilder([savedName, bytes] {
                    return tr("Saved %1 (%2)").arg(savedName, formatLocalizedBytes(bytes));
                });
                if (quitAfter)
                    emit readyToQuit();
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void Backend::extractToPath(const QString &path, const QList<pdfops::PageSpec> &subset) {
    if (m_busy || subset.isEmpty() || path.isEmpty())
        return;

    const QList<pdfops::PageSpec> subsetCopy = resolveStampImages(subset);
    const QString fileName = QFileInfo(path).fileName();
    setBusyBuilder(true, [fileName] { return tr("Extracting to %1…").arg(fileName); });

    auto locker = std::make_shared<QEventLoopLocker>();
    QThread *worker = QThread::create([this, subset = subsetCopy, path, locker]() {
        QString err;
        const bool ok = pdfops::writePdf(subset, path, &err);
        const qint64 bytes = ok ? QFileInfo(path).size() : 0;
        const int count = subset.size();
        QMetaObject::invokeMethod(
            this,
            [this, ok, err, path, bytes, count, locker]() {
                Q_UNUSED(locker);
                setBusyBuilder(false);
                if (!ok) {
                    setStatusBuilder([err] { return err; }, true);
                    return;
                }
                const QString name = QFileInfo(path).fileName();
                setStatusBuilder([count, name, bytes] {
                    return tr("Extracted %Ln pages to %1 (%2)", "", count).arg(name, formatLocalizedBytes(bytes));
                });
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void Backend::compressToPath(const QString &path, const QString &preset) {
    if (m_busy || empty() || path.isEmpty())
        return;

    const QList<pdfops::PageSpec> pagesCopy = resolveStampImages(m_model.pages());
    const QString fileName = QFileInfo(path).fileName();
    setBusyBuilder(true, [fileName] { return tr("Compressing %1…").arg(fileName); });

    auto locker = std::make_shared<QEventLoopLocker>();
    QThread *worker = QThread::create([this, pagesCopy, path, preset, locker]() {
        QString err;
        auto res = pdfops::writeAndCompressPdf(pagesCopy, path, preset, &err);
        QMetaObject::invokeMethod(
            this,
            [this, res, err, path, locker]() {
                Q_UNUSED(locker);
                setBusyBuilder(false);
                if (!res) {
                    setStatusBuilder([err] { return err; }, true);
                    return;
                }
                const QString name = QFileInfo(path).fileName();
                const qint64 before = res->beforeBytes;
                const qint64 after = res->afterBytes;
                const int pct = before > 0 ? static_cast<int>(std::llround(100.0 * (before - after) / before)) : 0;
                if (pct > 0) {
                    setStatusBuilder([name, before, after, pct] {
                        return tr("Compressed %1: %2 → %3 (−%4%)")
                            .arg(name, formatLocalizedBytes(before), formatLocalizedBytes(after),
                                 QLocale().toString(pct));
                    });
                } else {
                    setStatusBuilder([name, after] {
                        return tr("Saved compressed %1 (%2)").arg(name, formatLocalizedBytes(after));
                    });
                }
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void Backend::splitToDirectory(const QString &directory, const QList<QList<int>> &groups) {
    if (m_busy || empty() || directory.isEmpty() || groups.isEmpty())
        return;

    const QList<pdfops::PageSpec> allPages = resolveStampImages(m_model.pages());
    const QString stem = baseDocumentStem();
    setBusyBuilder(true, [] { return tr("Splitting PDF…"); });

    auto locker = std::make_shared<QEventLoopLocker>();
    QThread *worker = QThread::create([this, allPages, directory, stem, groups, locker]() {
        QString err;
        int written = 0;
        const int pad = std::max(2, static_cast<int>(QString::number(groups.size()).size()));
        for (int g = 0; g < groups.size(); ++g) {
            QList<pdfops::PageSpec> part;
            for (int idx : groups[g]) {
                if (idx >= 0 && idx < allPages.size())
                    part.append(allPages.at(idx));
            }
            if (part.isEmpty())
                continue;
            const QString outPath = QDir(directory).filePath(
                QString("%1-%2.pdf").arg(stem).arg(g + 1, pad, 10, QLatin1Char('0')));
            if (!pdfops::writePdf(part, outPath, &err))
                break;
            ++written;
        }
        const bool ok = err.isEmpty() && written > 0;
        QMetaObject::invokeMethod(
            this,
            [this, ok, err, written, directory, locker]() {
                Q_UNUSED(locker);
                setBusyBuilder(false);
                if (!ok) {
                    setStatusBuilder([err] { return err; }, true);
                    return;
                }
                const QString folderName = QFileInfo(directory).fileName();
                setStatusBuilder([written, folderName] {
                    return tr("Split into %Ln files in %1", "", written).arg(folderName);
                });
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void Backend::clearStatus() {
    m_statusBuilder = {};
    if (m_statusText.isEmpty() && !m_statusIsError)
        return;
    m_statusText.clear();
    m_statusIsError = false;
    emit statusChanged();
}

void Backend::retranslate() {
    if (m_statusBuilder) {
        m_statusText = m_statusBuilder();
        emit statusChanged();
    }
    if (m_busy && m_busyBuilder) {
        m_busyText = m_busyBuilder();
        emit busyChanged();
    }
}

Backend::Snapshot Backend::captureSnapshot() const {
    QSet<int> selIds;
    for (int idx : m_model.selectedIndices())
        selIds.insert(m_model.pages().at(idx).id);
    return {m_model.pages(), m_currentIndex, selIds};
}

void Backend::pushUndoSnapshot() {
    m_undoStack.append(captureSnapshot());
    while (m_undoStack.size() > MaxUndoSteps)
        m_undoStack.removeFirst();
    m_redoStack.clear();
}

void Backend::applyPages(const QList<pdfops::PageSpec> &nextPages, int nextCurrent, const QSet<int> &nextSelected) {
    m_model.replaceAll(nextPages, nextSelected);
    m_currentIndex = nextPages.isEmpty() ? -1 : std::clamp(nextCurrent, 0, static_cast<int>(nextPages.size()) - 1);
    if (m_currentIndex >= 0)
        m_anchorIndex = m_currentIndex;
    if (nextPages.isEmpty() && m_readMode) {
        m_readMode = false;
        emit readModeChanged();
    }
    recomputeSourceMetrics();
    rebuildOutlineModel();
    emit stateChanged();
    emit currentIndexChanged();
    if (!m_searchQuery.isEmpty())
        startSearch(m_searchQuery);
}

void Backend::recomputeSourceMetrics() {
    QSet<QString> uniqueSources;
    qint64 total = 0;
    for (const auto &p : m_model.pages()) {
        if (!uniqueSources.contains(p.sourcePath)) {
            uniqueSources.insert(p.sourcePath);
            total += m_sourceSizes.value(p.sourcePath, QFileInfo(p.sourcePath).size());
        }
    }
    m_sourceFileCount = uniqueSources.size();
    m_estimatedBytes = total;
}

void Backend::rebuildOutlineModel() {
    QVariantList next;
    QSet<QString> seenSources;
    const auto &curPages = m_model.pages();

    // Map each (sourcePath, sourcePage) to its first live index in the workspace.
    QHash<QString, int> pageIndexLookup;
    for (int i = 0; i < curPages.size(); ++i) {
        const auto &p = curPages.at(i);
        const QString key = p.sourcePath + QLatin1Char('#') + QString::number(p.sourcePage);
        if (!pageIndexLookup.contains(key))
            pageIndexLookup.insert(key, i);
    }

    for (const auto &p : curPages) {
        if (seenSources.contains(p.sourcePath))
            continue;
        seenSources.insert(p.sourcePath);
        const auto entries = m_sourceOutlines.value(p.sourcePath);
        for (const auto &entry : entries) {
            const QString key = entry.sourcePath + QLatin1Char('#') + QString::number(entry.sourcePage);
            if (!pageIndexLookup.contains(key))
                continue;
            next.append(QVariantMap{
                {QStringLiteral("title"), entry.title},
                {QStringLiteral("pageIndex"), pageIndexLookup.value(key)},
                {QStringLiteral("depth"), entry.depth},
            });
        }
    }

    if (next != m_outlineItems) {
        m_outlineItems = std::move(next);
        emit outlineChanged();
    }
}

void Backend::rebuildMatchRectMap() {
    QVariantMap byPage;
    for (int i = 0; i < m_searchHits.size(); ++i) {
        const auto &hit = m_searchHits.at(i);
        const QString key = QString::number(hit.pageIndex);
        QVariantList list = byPage.value(key).toList();
        list.append(QVariantMap{
            {QStringLiteral("x"), hit.rect.x()},
            {QStringLiteral("y"), hit.rect.y()},
            {QStringLiteral("w"), hit.rect.width()},
            {QStringLiteral("h"), hit.rect.height()},
            {QStringLiteral("active"), i == m_currentMatchIndex},
        });
        byPage.insert(key, list);
    }
    m_matchRectsByPage = std::move(byPage);
}

void Backend::focusActiveMatch() {
    if (m_currentMatchIndex < 0 || m_currentMatchIndex >= m_searchHits.size())
        return;
    jumpToPage(m_searchHits.at(m_currentMatchIndex).pageIndex);
}

QString Backend::suggestedFolder() const {
    if (!m_lastFolder.isEmpty() && QDir(m_lastFolder).exists())
        return m_lastFolder;
    if (!m_savedPath.isEmpty())
        return QFileInfo(m_savedPath).absolutePath();
    if (!m_primarySourcePath.isEmpty())
        return QFileInfo(m_primarySourcePath).absolutePath();
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(docs).exists() ? docs : QDir::homePath();
}

QString Backend::baseDocumentStem() const {
    const QString ref = !m_savedPath.isEmpty() ? m_savedPath : m_primarySourcePath;
    const QString stem = QFileInfo(ref).completeBaseName();
    return stem.isEmpty() ? QStringLiteral("document") : stem;
}

QUrl Backend::suggestedSaveUrl(const QString &suffixTag) const {
    const QString stem = baseDocumentStem();
    const QString name = suffixTag.isEmpty() ? (stem + QStringLiteral(".pdf"))
                                             : QString("%1-%2.pdf").arg(stem, suffixTag);
    return QUrl::fromLocalFile(QDir(suggestedFolder()).filePath(name));
}

void Backend::setStatusBuilder(std::function<QString()> builder, bool isError) {
    m_statusBuilder = std::move(builder);
    m_statusText = m_statusBuilder ? m_statusBuilder() : QString();
    m_statusIsError = isError;
    emit statusChanged();
}

void Backend::setBusyBuilder(bool busy, std::function<QString()> builder) {
    m_busy = busy;
    m_busyBuilder = busy ? std::move(builder) : std::function<QString()>{};
    m_busyText = (busy && m_busyBuilder) ? m_busyBuilder() : QString();
    emit busyChanged();
}

QList<pdfops::PageSpec> Backend::resolveStampImages(const QList<pdfops::PageSpec> &pages) const {
    QList<pdfops::PageSpec> out = pages;
    for (auto &page : out) {
        for (auto &st : page.stamps) {
            if (st.kind == QLatin1String("signature") && st.resolvedImage.isNull() && !st.signatureName.isEmpty())
                st.resolvedImage = m_signatures->image(st.signatureName);
        }
    }
    return out;
}

void Backend::adoptSavedFile(const QString &path) {
    const QFileInfo fi(path);
    const QString canonical = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    m_savedPath = canonical;
    m_primarySourcePath = canonical;
    m_lastFolder = fi.absolutePath();

    auto info = pdfops::inspectFile(canonical);
    if (!info) {
        m_savedPages = m_model.pages();
        emit stateChanged();
        return;
    }

    if (m_provider)
        m_provider->resetSources();
    const int srcId = m_provider ? m_provider->registerSource(info->path, false) : 1;
    m_sourceSizes.clear();
    m_sourceSizes.insert(info->path, info->fileSize);
    m_sourceOutlines.clear();
    if (!info->outline.isEmpty())
        m_sourceOutlines.insert(info->path, info->outline);

    QList<pdfops::PageSpec> reloaded;
    reloaded.reserve(info->pages.size());
    for (auto &page : info->pages) {
        page.id = m_nextPageId++;
        page.sourceId = srcId;
        reloaded.append(page);
    }
    m_undoStack.clear();
    m_redoStack.clear();
    m_savedPages = reloaded;
    applyPages(reloaded, std::clamp(m_currentIndex, 0, static_cast<int>(reloaded.size()) - 1), {});
    emit renderGenerationChanged();
}
