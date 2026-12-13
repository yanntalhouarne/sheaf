#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QSet>

#include "pdfops.h"

class PageModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)

public:
    enum Role {
        PageIdRole = Qt::UserRole + 1,
        SourceIdRole,
        SourceNameRole,
        SourcePageRole,
        SourcePageNumberRole,
        IsImageRole,
        RotationRole,
        WidthPtRole,
        HeightPtRole,
        AspectRole,
        SelectedRole,
        StampsRole
    };
    Q_ENUM(Role)

    explicit PageModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_pages.size(); }
    int selectedCount() const { return m_selectedIds.size(); }
    const QList<pdfops::PageSpec> &pages() const { return m_pages; }

    void replaceAll(const QList<pdfops::PageSpec> &pages, const QSet<int> &preserveSelectedIds = {});
    void clear();

    bool isSelectedIndex(int index) const;
    void setSelectedIndex(int index, bool selected);
    void toggleSelectedIndex(int index);
    void selectRange(int fromIndex, int toIndex);
    void selectAll();
    void clearSelection();

    // Sorted 0-based indices of all currently selected pages.
    QList<int> selectedIndices() const;
    // Selected indices if any are selected; otherwise {currentIndex} when valid.
    QList<int> targetIndices(int currentIndex) const;

    // Effective page dimensions accounting for extraRotation.
    QSizeF effectiveSizePt(int index) const;

signals:
    void countChanged();
    void selectionChanged();

private:
    QList<pdfops::PageSpec> m_pages;
    QSet<int> m_selectedIds;
};
