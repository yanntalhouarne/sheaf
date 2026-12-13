#pragma once

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVariantList>

#include <functional>

#include "pagemodel.h"
#include "pdfops.h"

class FilePicker;
class PageProvider;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(PageModel *pages READ pages CONSTANT)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY stateChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(bool empty READ empty NOTIFY stateChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY stateChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY stateChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString busyText READ busyText NOTIFY busyChanged)
    Q_PROPERTY(int renderGeneration READ renderGeneration NOTIFY renderGenerationChanged)
    Q_PROPERTY(QString documentName READ documentName NOTIFY stateChanged)
    Q_PROPERTY(QString savedPath READ savedPath NOTIFY stateChanged)
    Q_PROPERTY(qint64 estimatedBytes READ estimatedBytes NOTIFY stateChanged)
    Q_PROPERTY(int sourceFileCount READ sourceFileCount NOTIFY stateChanged)
    Q_PROPERTY(bool ghostscriptAvailable READ ghostscriptAvailable CONSTANT)
    Q_PROPERTY(qreal currentWidthPt READ currentWidthPt NOTIFY currentIndexChanged)
    Q_PROPERTY(qreal currentHeightPt READ currentHeightPt NOTIFY currentIndexChanged)
    Q_PROPERTY(int currentSourceId READ currentSourceId NOTIFY currentIndexChanged)
    Q_PROPERTY(int currentSourcePage READ currentSourcePage NOTIFY currentIndexChanged)
    Q_PROPERTY(int currentRotation READ currentRotation NOTIFY currentIndexChanged)
    Q_PROPERTY(QString currentSourceName READ currentSourceName NOTIFY currentIndexChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)

public:
    explicit Backend(FilePicker *picker = nullptr, PageProvider *provider = nullptr, QObject *parent = nullptr);

    PageModel *pages() { return &m_model; }
    int pageCount() const { return m_model.count(); }
    int selectedCount() const { return m_model.selectedCount(); }
    int currentIndex() const { return m_currentIndex; }
    void setCurrentIndex(int index);

    bool empty() const { return m_model.count() == 0; }
    bool dirty() const;
    bool canUndo() const { return !m_undoStack.isEmpty(); }
    bool canRedo() const { return !m_redoStack.isEmpty(); }
    bool busy() const { return m_busy; }
    QString busyText() const { return m_busyText; }
    int renderGeneration() const;
    QString documentName() const;
    QString savedPath() const { return m_savedPath; }
    qint64 estimatedBytes() const { return m_estimatedBytes; }
    int sourceFileCount() const { return m_sourceFileCount; }
    bool ghostscriptAvailable() const { return m_ghostscriptAvailable; }

    qreal currentWidthPt() const;
    qreal currentHeightPt() const;
    int currentSourceId() const;
    int currentSourcePage() const;
    int currentRotation() const;
    QString currentSourceName() const;

    QString statusText() const { return m_statusText; }
    bool statusIsError() const { return m_statusIsError; }

    // File operations
    Q_INVOKABLE void openFilesDialog();
    Q_INVOKABLE void addFilesDialog();
    Q_INVOKABLE bool openPaths(const QStringList &paths, bool append = false, int insertAt = -1);
    Q_INVOKABLE bool openUrls(const QVariantList &urls, bool append = false, int insertAt = -1);
    Q_INVOKABLE void clearDocument();

    // Page editing (all undoable)
    Q_INVOKABLE void rotateSelected(int deltaDegrees);
    Q_INVOKABLE void rotateAt(int index, int deltaDegrees);
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void deleteAt(int index);
    Q_INVOKABLE void duplicateSelected();
    Q_INVOKABLE void movePage(int fromIndex, int toIndex);
    Q_INVOKABLE void moveSelectedBy(int delta);
    Q_INVOKABLE void reverseOrder();

    // Selection
    Q_INVOKABLE void toggleSelect(int index);
    Q_INVOKABLE void selectRangeTo(int index);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();

    // History
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Export / Save / Extract / Compress / Split
    Q_INVOKABLE void requestSave(bool quitAfter = false);
    Q_INVOKABLE void requestSaveAs(bool quitAfter = false);
    Q_INVOKABLE void requestExtractSelected();
    Q_INVOKABLE void requestCompress(const QString &preset);
    Q_INVOKABLE QString validateSplit(const QString &mode, int everyN, const QString &rangesSpec) const;
    Q_INVOKABLE bool requestSplit(const QString &mode, int everyN, const QString &rangesSpec);

    // Direct asynchronous triggers (used by both picker callbacks and tests)
    void saveToPath(const QString &path, bool updateWorkspaceTarget, bool quitAfter = false);
    void extractToPath(const QString &path, const QList<pdfops::PageSpec> &subset);
    void compressToPath(const QString &path, const QString &preset);
    void splitToDirectory(const QString &directory, const QList<QList<int>> &groups);

    Q_INVOKABLE void clearStatus();

public slots:
    // Rebuilds live-translated status/busy strings when the Omarchy language switches.
    void retranslate();

signals:
    void stateChanged();
    void selectionChanged();
    void currentIndexChanged();
    void busyChanged();
    void renderGenerationChanged();
    void statusChanged();
    void readyToQuit();

private:
    struct Snapshot {
        QList<pdfops::PageSpec> pages;
        int currentIndex = -1;
        QSet<int> selectedIds;
    };

    struct PendingSplit {
        QList<QList<int>> groups;
    };

    Snapshot captureSnapshot() const;
    void pushUndoSnapshot();
    void applyPages(const QList<pdfops::PageSpec> &nextPages, int nextCurrent, const QSet<int> &nextSelected);
    void recomputeSourceMetrics();
    QString suggestedFolder() const;
    QUrl suggestedSaveUrl(const QString &suffixTag) const;
    QString baseDocumentStem() const;
    void setStatusBuilder(std::function<QString()> builder, bool isError = false);
    void setBusyBuilder(bool busy, std::function<QString()> builder = {});
    void adoptSavedFile(const QString &path);
    std::optional<QList<QList<int>>> buildSplitGroups(const QString &mode, int everyN,
                                                      const QString &rangesSpec, QString *error) const;

    FilePicker *m_picker = nullptr;
    PageProvider *m_provider = nullptr;
    PageModel m_model;
    QList<pdfops::PageSpec> m_savedPages;
    QList<Snapshot> m_undoStack;
    QList<Snapshot> m_redoStack;

    int m_nextPageId = 1;
    int m_currentIndex = -1;
    int m_anchorIndex = 0;

    QString m_primarySourcePath;
    QString m_savedPath;
    QString m_lastFolder;
    QHash<QString, qint64> m_sourceSizes;
    qint64 m_estimatedBytes = 0;
    int m_sourceFileCount = 0;
    bool m_ghostscriptAvailable = false;

    bool m_busy = false;
    QString m_busyText;
    std::function<QString()> m_busyBuilder;

    QString m_statusText;
    bool m_statusIsError = false;
    std::function<QString()> m_statusBuilder;

    // Context carried across an asynchronous portal dialog.
    bool m_quitAfterSave = false;
    QList<pdfops::PageSpec> m_pendingExtractPages;
    QString m_pendingCompressPreset;
    PendingSplit m_pendingSplit;
};
