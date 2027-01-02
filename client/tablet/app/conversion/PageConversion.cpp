#include "PageConversion.h"
#include "ConversionRequest.h"
#include <utility>

// Queued, since a source and its hash change separately.
PageConversion::PageConversion(QObject *parent) : QObject(parent) {
    connect(this, &PageConversion::countChanged, this, &PageConversion::sendBlockEdits, Qt::QueuedConnection);
    connect(this, &PageConversion::sourceChanged, this, &PageConversion::sendBlockEdits, Qt::QueuedConnection);
}

void PageConversion::setInkStore(InkStore *ink) {
    if (m_ink) disconnect(m_ink, nullptr, this, nullptr);
    m_ink = ink;
    if (m_ink) connect(m_ink, &InkStore::changed, this, &PageConversion::countChanged);
    emit countChanged();
}

int PageConversion::count() const { return m_ink ? int(convertible(m_ink->state()).size()) : 0; }

void PageConversion::convert() {
    if (std::exchange(m_converting, true)) return;
    connect(m_evidence, &PageEvidence::settled, this, &PageConversion::queue, Qt::SingleShotConnection);
    m_evidence->settle();
}

void PageConversion::queue() {
    m_converting = false;
    const InkState &ink = m_ink->state();
    std::vector<api::InkGroup> shown;
    for (const GroupId &group : convertible(ink))
        if (auto each = m_evidence->evidence(group.uuid.toString(QUuid::WithoutBraces), ink.groups.at(group).revision))
            shown.push_back(std::move(*each));
    if (const auto request = conversionRequest(ink, m_notePath, m_sourceHash, m_source, shown))
        m_ink->dispatch(*request);
    if (const int groups = count()) emit leftOut(groups);
}

void PageConversion::sendBlockEdits() {
    if (!m_ink) return;
    for (const InkAction &action : blockEditActions(m_ink->state(), m_notePath, m_sourceHash, m_source))
        m_ink->dispatch(action);
}
