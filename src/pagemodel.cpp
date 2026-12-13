#include "pagemodel.h"

#include <algorithm>

PageModel::PageModel(QObject *parent) : QAbstractListModel(parent) {}

int PageModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_pages.size();
}

QVariant PageModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_pages.size())
        return {};
    const pdfops::PageSpec &page = m_pages.at(index.row());
    const bool swapped = (pdfops::normalizeRotation(page.extraRotation) % 180) != 0;
    const qreal effW = swapped ? page.heightPt : page.widthPt;
    const qreal effH = swapped ? page.widthPt : page.heightPt;

    switch (role) {
    case PageIdRole:
        return page.id;
    case SourceIdRole:
        return page.sourceId;
    case SourceNameRole:
        return page.sourceName;
    case SourcePageRole:
        return page.sourcePage;
    case SourcePageNumberRole:
        return page.sourcePage + 1;
    case IsImageRole:
        return page.isImage;
    case RotationRole:
        return pdfops::normalizeRotation(page.extraRotation);
    case WidthPtRole:
        return effW;
    case HeightPtRole:
        return effH;
    case AspectRole:
        return effH > 0.0 ? (effW / effH) : (612.0 / 792.0);
    case SelectedRole:
        return m_selectedIds.contains(page.id);
    case StampsRole: {
        QVariantList list;
        list.reserve(page.stamps.size());
        for (const auto &st : page.stamps) {
            list.append(QVariantMap{
                {QStringLiteral("id"), st.id},
                {QStringLiteral("kind"), st.kind},
                {QStringLiteral("signatureName"), st.signatureName},
                {QStringLiteral("text"), st.text},
                {QStringLiteral("x"), st.x},
                {QStringLiteral("y"), st.y},
                {QStringLiteral("w"), st.w},
                {QStringLiteral("h"), st.h},
                {QStringLiteral("fontSizePt"), st.fontSizePt},
                {QStringLiteral("colorHex"), st.colorHex},
            });
        }
        return list;
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> PageModel::roleNames() const {
    return {
        {PageIdRole, "pageId"},
        {SourceIdRole, "sourceId"},
        {SourceNameRole, "sourceName"},
        {SourcePageRole, "sourcePage"},
        {SourcePageNumberRole, "sourcePageNumber"},
        {IsImageRole, "isImage"},
        {RotationRole, "extraRotation"},
        {WidthPtRole, "widthPt"},
        {HeightPtRole, "heightPt"},
        {AspectRole, "aspect"},
        {SelectedRole, "selected"},
        {StampsRole, "stamps"},
    };
}

void PageModel::replaceAll(const QList<pdfops::PageSpec> &pages, const QSet<int> &preserveSelectedIds) {
    const int oldCount = m_pages.size();
    const QSet<int> oldSelected = m_selectedIds;

    // Fast path: same ordered page IDs (e.g., in-place rotation) updates rows
    // without tearing down GridView delegates or flickering thumbnails.
    bool sameOrder = (pages.size() == m_pages.size());
    if (sameOrder) {
        for (int i = 0; i < pages.size(); ++i) {
            if (pages[i].id != m_pages[i].id) {
                sameOrder = false;
                break;
            }
        }
    }

    QSet<int> validIds;
    for (const auto &p : pages)
        validIds.insert(p.id);
    QSet<int> nextSelected = preserveSelectedIds;
    nextSelected.intersect(validIds);

    if (sameOrder) {
        m_pages = pages;
        m_selectedIds = nextSelected;
        if (!m_pages.isEmpty())
            emit dataChanged(index(0), index(m_pages.size() - 1));
    } else {
        beginResetModel();
        m_pages = pages;
        m_selectedIds = nextSelected;
        endResetModel();
    }

    if (m_pages.size() != oldCount)
        emit countChanged();
    if (m_selectedIds != oldSelected)
        emit selectionChanged();
}

void PageModel::clear() {
    replaceAll({}, {});
}

bool PageModel::isSelectedIndex(int idx) const {
    if (idx < 0 || idx >= m_pages.size())
        return false;
    return m_selectedIds.contains(m_pages.at(idx).id);
}

void PageModel::setSelectedIndex(int idx, bool selected) {
    if (idx < 0 || idx >= m_pages.size())
        return;
    const int id = m_pages.at(idx).id;
    const bool had = m_selectedIds.contains(id);
    if (had == selected)
        return;
    if (selected)
        m_selectedIds.insert(id);
    else
        m_selectedIds.remove(id);
    emit dataChanged(index(idx), index(idx), {SelectedRole});
    emit selectionChanged();
}

void PageModel::toggleSelectedIndex(int idx) {
    setSelectedIndex(idx, !isSelectedIndex(idx));
}

void PageModel::selectRange(int fromIndex, int toIndex) {
    if (m_pages.isEmpty())
        return;
    const int lo = std::clamp(std::min(fromIndex, toIndex), 0, static_cast<int>(m_pages.size()) - 1);
    const int hi = std::clamp(std::max(fromIndex, toIndex), 0, static_cast<int>(m_pages.size()) - 1);
    const QSet<int> before = m_selectedIds;
    for (int i = lo; i <= hi; ++i)
        m_selectedIds.insert(m_pages.at(i).id);
    if (m_selectedIds != before) {
        emit dataChanged(index(lo), index(hi), {SelectedRole});
        emit selectionChanged();
    }
}

void PageModel::selectAll() {
    if (m_pages.isEmpty())
        return;
    const QSet<int> before = m_selectedIds;
    for (const auto &p : m_pages)
        m_selectedIds.insert(p.id);
    if (m_selectedIds != before) {
        emit dataChanged(index(0), index(m_pages.size() - 1), {SelectedRole});
        emit selectionChanged();
    }
}

void PageModel::clearSelection() {
    if (m_selectedIds.isEmpty())
        return;
    m_selectedIds.clear();
    if (!m_pages.isEmpty())
        emit dataChanged(index(0), index(m_pages.size() - 1), {SelectedRole});
    emit selectionChanged();
}

QList<int> PageModel::selectedIndices() const {
    QList<int> result;
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_selectedIds.contains(m_pages.at(i).id))
            result.append(i);
    }
    return result;
}

QList<int> PageModel::targetIndices(int currentIndex) const {
    QList<int> sel = selectedIndices();
    if (!sel.isEmpty())
        return sel;
    if (currentIndex >= 0 && currentIndex < m_pages.size())
        return {currentIndex};
    return {};
}

QSizeF PageModel::effectiveSizePt(int idx) const {
    if (idx < 0 || idx >= m_pages.size())
        return {};
    const auto &p = m_pages.at(idx);
    const bool swapped = (pdfops::normalizeRotation(p.extraRotation) % 180) != 0;
    return swapped ? QSizeF(p.heightPt, p.widthPt) : QSizeF(p.widthPt, p.heightPt);
}
