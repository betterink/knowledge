#include "DiscoveredInstances.h"
#include <algorithm>

namespace {

const DnsName coreService{QByteArrayLiteral("\x0a_knowledge\x04_tcp\x05local\0")};
constexpr qsizetype recordLimit = 512;
// Goodbyes and cache flushes take effect after one second.
constexpr qint64 graceMs = 1000;

// Empty unless name is a Core instance; python-zeroconf splits its label at dots.
QByteArray instanceName(DnsName name) {
    QByteArrayList labels;
    for (; name.wire.at(0); name = name.parent()) {
        if (name == coreService) return labels.join('.');
        labels.append(name.label());
    }
    return {};
}

} // namespace

int DiscoveredInstances::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant DiscoveredInstances::data(const QModelIndex &index, int role) const {
    const Instance &instance = m_rows.at(index.row()).instance;
    switch (role) {
    case NameRole: return instance.name;
    case AddressRole: return instance.addresses.first().toString();
    case PortRole: return instance.port;
    case InstanceIdRole: return instance.instanceId;
    case VersionRole: return instance.version;
    default: return {};
    }
}

QHash<int, QByteArray> DiscoveredInstances::roleNames() const {
    return {{NameRole, "name"},
            {AddressRole, "address"},
            {PortRole, "port"},
            {InstanceIdRole, "instanceId"},
            {VersionRole, "version"}};
}

bool DiscoveredInstances::receive(const QByteArray &datagram, const QHostAddress &sender, qint64 nowMs) {
    QList<DnsRecord> records = parseResponse(datagram);
    std::stable_sort(records.begin(), records.end(),
                     [](const DnsRecord &a, const DnsRecord &b) { return a.data.index() < b.data.index(); });
    QList<DnsName> learned;
    for (const DnsRecord &record : std::as_const(records)) {
        if (!accepts(record) || !store(record, sender, nowMs)) continue;
        if (const auto *pointer = std::get_if<DnsPointer>(&record.data)) learned.append(pointer->target);
    }
    expire(nowMs);
    return std::any_of(learned.cbegin(), learned.cend(), [this](const DnsName &name) { return !resolve(name); });
}

void DiscoveredInstances::expire(qint64 nowMs) {
    m_records.removeIf([nowMs](const Cached &cached) { return cached.expiresMs <= nowMs; });
    updateRows();
}

std::optional<qint64> DiscoveredInstances::nextExpiry() const {
    const auto next = std::min_element(m_records.cbegin(), m_records.cend(),
                                       [](const Cached &a, const Cached &b) { return a.expiresMs < b.expiresMs; });
    return next == m_records.cend() ? std::nullopt : std::optional(next->expiresMs);
}

QList<DnsQuestion> DiscoveredInstances::questions(qint64 nowMs) const {
    QList<DnsQuestion> questions{{coreService, DnsType::Pointer}};
    const auto ask = [&](const DnsName &name, DnsType type, const QList<const Cached *> &known) {
        const auto fresh = [nowMs](const Cached *each) { return each->expiresMs - nowMs >= each->record.ttl * 500LL; };
        if (std::none_of(known.cbegin(), known.cend(), fresh)) questions.append({name, type});
    };
    for (const Cached &cached : m_records) {
        const auto *pointer = std::get_if<DnsPointer>(&cached.record.data);
        if (!pointer) continue;
        const auto services = newestFirst<DnsService>(pointer->target);
        ask(pointer->target, DnsType::Service, services);
        ask(pointer->target, DnsType::Text, newestFirst<DnsText>(pointer->target));
        if (services.isEmpty()) continue;
        const DnsName &host = std::get<DnsService>(services.first()->record.data).target;
        ask(host, DnsType::Address, newestFirst<QHostAddress>(host));
    }
    return questions;
}

QList<Instance> DiscoveredInstances::withId(const QString &instanceId) const {
    QList<Instance> matches;
    for (const Row &row : m_rows)
        if (row.instance.instanceId == instanceId) matches.append(row.instance);
    return matches;
}

bool DiscoveredInstances::accepts(const DnsRecord &record) const {
    if (const auto *pointer = std::get_if<DnsPointer>(&record.data))
        return record.name == coreService && !instanceName(pointer->target).isEmpty();
    if (!std::holds_alternative<QHostAddress>(record.data)) return !instanceName(record.name).isEmpty();
    return std::any_of(m_records.cbegin(), m_records.cend(), [&](const Cached &cached) {
        const auto *service = std::get_if<DnsService>(&cached.record.data);
        return service && service->target == record.name;
    });
}

// True when the record was not cached before.
bool DiscoveredInstances::store(const DnsRecord &record, const QHostAddress &sender, qint64 nowMs) {
    Cached *known = nullptr;
    for (Cached &cached : m_records) {
        if (!(cached.record.name == record.name) || cached.record.data.index() != record.data.index()) continue;
        if (cached.record.data == record.data) known = &cached;
        else if (record.cacheFlush && cached.receivedMs < nowMs - graceMs)
            cached.expiresMs = std::min(cached.expiresMs, nowMs + graceMs);
    }
    if (record.ttl == 0) {
        if (known) known->expiresMs = std::min(known->expiresMs, nowMs + graceMs);
        return false;
    }
    if (!known && m_records.size() >= recordLimit) return false;
    const auto *address = std::get_if<QHostAddress>(&record.data);
    const bool selfAnnounced = (known && known->selfAnnounced) || (address && *address == sender);
    const Cached stored{record, nowMs, nowMs + record.ttl * 1000LL, selfAnnounced};
    if (known) *known = stored;
    else m_records.append(stored);
    return !known;
}

template <class Data>
QList<const DiscoveredInstances::Cached *> DiscoveredInstances::newestFirst(const DnsName &name) const {
    QList<const Cached *> matches;
    for (const Cached &cached : m_records)
        if (std::holds_alternative<Data>(cached.record.data) && cached.record.name == name) matches.append(&cached);
    std::stable_sort(matches.begin(), matches.end(),
                     [](const Cached *a, const Cached *b) { return a->receivedMs > b->receivedMs; });
    return matches;
}

std::optional<Instance> DiscoveredInstances::resolve(const DnsName &name) const {
    const auto services = newestFirst<DnsService>(name);
    const auto texts = newestFirst<DnsText>(name);
    if (services.isEmpty() || texts.isEmpty()) return {};
    const auto &service = std::get<DnsService>(services.first()->record.data);
    const auto &text = std::get<DnsText>(texts.first()->record.data);
    auto hosts = newestFirst<QHostAddress>(service.target);
    if (hosts.isEmpty()) return {};
    std::stable_partition(hosts.begin(), hosts.end(), [](const Cached *host) { return host->selfAnnounced; });
    Instance instance{QString::fromUtf8(instanceName(name)),
                      {},
                      service.port,
                      QString::fromUtf8(text.value("id")),
                      QString::fromUtf8(text.value("v"))};
    for (const Cached *host : std::as_const(hosts))
        instance.addresses.append(std::get<QHostAddress>(host->record.data));
    return instance;
}

void DiscoveredInstances::updateRows() {
    QList<Row> next;
    for (const Cached &cached : std::as_const(m_records))
        if (const auto *pointer = std::get_if<DnsPointer>(&cached.record.data))
            if (const auto instance = resolve(pointer->target)) next.append({pointer->target, *instance});
    const auto find = [](const QList<Row> &rows, const DnsName &name) {
        const auto row = std::find_if(rows.cbegin(), rows.cend(), [&](const Row &each) { return each.name == name; });
        return row == rows.cend() ? -1 : static_cast<int>(row - rows.cbegin());
    };
    for (int row = rowCount() - 1; row >= 0; --row) {
        if (find(next, m_rows.at(row).name) >= 0) continue;
        beginRemoveRows({}, row, row);
        m_rows.removeAt(row);
        endRemoveRows();
    }
    for (const Row &each : std::as_const(next)) {
        const int row = find(m_rows, each.name);
        if (row < 0) {
            beginInsertRows({}, rowCount(), rowCount());
            m_rows.append(each);
            endInsertRows();
        } else if (!(m_rows.at(row).instance == each.instance)) {
            m_rows[row] = each;
            emit dataChanged(index(row), index(row));
        }
    }
}
