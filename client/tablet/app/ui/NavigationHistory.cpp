#include "NavigationHistory.h"
#include <algorithm>

namespace {
constexpr int limit = 20;
}

NavigationHistory::NavigationHistory(QObject *parent) : QAbstractListModel(parent), m_entries{Entry{}} {}

int NavigationHistory::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

QVariant NavigationHistory::data(const QModelIndex &index, int role) const {
    const Entry &entry = m_entries.at(index.row());
    switch (role) {
    case KindRole: return QVariant::fromValue(entry.kind);
    case PathRole: return entry.path;
    case LabelRole: return entry.label;
    default: return {};
    }
}

QHash<int, QByteArray> NavigationHistory::roleNames() const {
    return {{KindRole, "kind"}, {PathRole, "path"}, {LabelRole, "entryLabel"}};
}

void NavigationHistory::open(Kind kind, const QString &path, const QString &label) {
    if (kind == this->kind() && path == this->path()) return;
    if (canGoForward()) remove(m_current + 1, static_cast<int>(m_entries.size()) - 1);
    append({kind, path, label});
    if (m_entries.size() > limit) remove(0, 0);
    m_current = static_cast<int>(m_entries.size()) - 1;
    emit changed();
}

void NavigationHistory::back() {
    if (!canGoBack()) return;
    --m_current;
    emit changed();
}

void NavigationHistory::forward() {
    if (!canGoForward()) return;
    ++m_current;
    emit changed();
}

void NavigationHistory::reconcile(const QJSValue &exists) {
    reconcile([&](Kind kind, const QString &path) { return exists.call({static_cast<int>(kind), path}).toBool(); });
}

void NavigationHistory::reconcile(const Exists &exists) {
    const qsizetype rows = m_entries.size();
    const int kept = removeMissing(exists);
    const bool removed = m_entries.size() != rows;
    if (m_entries.isEmpty()) append({});
    const int next = mergeRepeats(std::max(0, kept));
    if (!removed && m_entries.size() == rows) return;
    m_current = next;
    emit changed();
}

// Returns the current index shifted past removed entries.
int NavigationHistory::removeMissing(const Exists &exists) {
    int next = m_current;
    for (int row = static_cast<int>(m_entries.size()) - 1; row >= 0; --row) {
        const Entry &entry = m_entries.at(row);
        if (exists(entry.kind, entry.path)) continue;
        remove(row, row);
        if (row <= m_current) --next;
    }
    return next;
}

// Keeps the current entry of a repeat; returns its new index.
int NavigationHistory::mergeRepeats(int current) {
    int next = current;
    for (int row = static_cast<int>(m_entries.size()) - 1; row > 0; --row) {
        const Entry &left = m_entries.at(row - 1);
        const Entry &right = m_entries.at(row);
        if (left.kind != right.kind || left.path != right.path) continue;
        const int repeat = row == next ? row - 1 : row;
        remove(repeat, repeat);
        if (repeat < next) --next;
    }
    return next;
}

void NavigationHistory::append(const Entry &entry) {
    const int row = static_cast<int>(m_entries.size());
    beginInsertRows({}, row, row);
    m_entries.append(entry);
    endInsertRows();
}

void NavigationHistory::remove(int first, int last) {
    beginRemoveRows({}, first, last);
    m_entries.remove(first, last - first + 1);
    endRemoveRows();
}
