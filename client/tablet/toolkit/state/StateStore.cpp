#include "StateStore.h"
#include <QtCore/QScopedValueRollback>

bool StateStore::replace(const QJsonObject &next) {
    if (m_notifying || m_snapshot == next) return false;
    m_snapshot = next;
    const QScopedValueRollback notifying(m_notifying, true);
    emit snapshotChanged();
    return true;
}
