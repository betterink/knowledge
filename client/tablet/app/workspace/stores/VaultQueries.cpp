#include "VaultQueries.h"
#include "MarkdownParser.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QLocale>
#include <QtCore/QTimer>
#include <QtCore/QUrl>

const QStringList VaultQueries::migrations{
    "CREATE TABLE response(path TEXT PRIMARY KEY, body BLOB NOT NULL,"
    " fetched_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
    "CREATE TABLE query_cache(key TEXT PRIMARY KEY, hash TEXT, body BLOB, fetched_at TEXT);"
    "DROP TABLE response",
};

void VaultQueries::defineFiles(QueryClient &client) {
    client.define("file",
                  {[](const QStringList &key) {
                       return "v1/files/" + QString::fromLatin1(QUrl::toPercentEncoding(key.value(1), "/"));
                   },
                   [](const QByteArray &body, QString *) {
                       const QString source = QString::fromUtf8(body);
                       return QVariantMap{
                           {"source", source},
                           {"hash", QString(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex())},
                           {"blocks", MarkdownParser::parse(source)},
                       };
                   }});
}

namespace {

QStringList toList(const std::vector<QString> &values) { return {values.begin(), values.end()}; }

QVariantMap toSource(const api::SourceResponse &response) {
    QVariantList transformations;
    for (const api::SourceTransformation &step : response.transformations) {
        QVariantList splices;
        for (const api::OffsetSplice &splice : step.splices)
            splices << QVariantMap{{"start", splice.start}, {"end", splice.end}, {"length", splice.length}};
        transformations << QVariantMap{{"from", step.fromSourceHash},
                                       {"to", step.toSourceHash},
                                       {"splices", splices},
                                       {"applied", toList(step.appliedProposalIds)}};
    }
    return {{"source", response.source},
            {"hash", response.sourceHash},
            {"blocks", MarkdownParser::parse(response.source)},
            {"transformations", transformations},
            {"unavailable", toList(response.unavailableHashes)},
            {"conflicts", toList(response.openConflictIds)}};
}

} // namespace

void VaultQueries::defineSources(QueryClient &client, std::function<QStringList(const QString &path)> outstanding) {
    client.define("source", {[](const QStringList &) { return QString("v1/conversions/source"); },
                             [](const QByteArray &body, QString *error) {
                                 const auto response = api::parse<api::SourceResponse>(body, error);
                                 return response ? QVariant(toSource(*response)) : QVariant();
                             },
                             [outstanding](const QStringList &key, const QVariant &held) {
                                 QStringList hashes = outstanding(key.value(1));
                                 if (held.isValid()) hashes.prepend(held.toMap().value("hash").toString());
                                 hashes.removeDuplicates();
                                 return api::encode(api::SourceRequest{key.value(1), {hashes.begin(), hashes.end()}});
                             },
                             [](const QVariant &data) { return data.toMap().value("hash").toString(); }});
}

static QString text(const api::PropertyValue &value);
static QString text(const api::TextValue &value) { return value.value; }
static QString text(const api::NumberValue &value) {
    return QString::number(value.value, 'f', QLocale::FloatingPointShortest);
}
static QString text(const api::BoolValue &value) { return value.value ? "Yes" : "No"; }
static QString text(const api::DateValue &value) { return value.value; }
// [[target|alias]] shows its alias, else the target as written.
static QString text(const api::LinkValue &value) { return value.raw.section('|', -1); }
static QString text(const api::ListValue &value) {
    QStringList items;
    for (const api::PropertyValue &item : value.items)
        items << text(item);
    return items.join(", ");
}
static QString text(const api::NullValue &) { return {}; }
static QString text(const api::PropertyValue &value) {
    return std::visit([](const auto &kind) { return text(kind); }, value);
}

// note.status and note["module type"] show as the property name.
static QString header(const QString &column) {
    if (column.startsWith("note[\"") && column.endsWith("\"]")) return column.mid(6, column.size() - 8);
    return column.startsWith("note.") ? column.mid(5) : column;
}

static QVariantMap toTable(const api::Dataview &view) {
    QVariantList columns;
    for (const QString &column : view.columns)
        columns << header(column);
    QList<std::pair<QString, QVariantList>> groups;
    for (const api::ViewRow &row : view.rows) {
        QVariantList cells;
        for (const QString &column : view.columns) {
            const auto value = row.values.find(column);
            cells << (value == row.values.end() ? QString() : text(value->second));
        }
        const QString title = row.group ? text(*row.group) : QString();
        if (groups.isEmpty() || groups.last().first != title) groups.append({title, {}});
        groups.last().second << QVariantMap{{"path", row.path}, {"cells", cells}};
    }
    QVariantList sections;
    for (const auto &[title, rows] : groups)
        sections << QVariantMap{{"title", title}, {"rows", rows}};
    const bool grouped = !view.rows.empty() && view.rows.front().group.has_value();
    return {{"columns", columns}, {"grouped", grouped}, {"groups", sections}, {"error", view.error.value_or("")}};
}

void VaultQueries::defineViews(QueryClient &client) {
    client.define("views", {[](const QStringList &) { return QString("v1/views"); },
                            [](const QByteArray &body, QString *error) {
                                const auto entries = api::parse<std::vector<api::ViewEntry>>(body, error);
                                if (!entries) return QVariant();
                                QVariantMap hosts;
                                for (const api::ViewEntry &entry : *entries) {
                                    QVariantMap ids = hosts.value(entry.host).toMap();
                                    ids.insert(entry.raw, entry.id);
                                    hosts.insert(entry.host, ids);
                                }
                                return QVariant(hosts);
                            }});
    client.define("view", {[](const QStringList &key) { return "v1/views/" + key.value(1); },
                           [](const QByteArray &body, QString *error) {
                               const auto view = api::parse<api::Dataview>(body, error);
                               return view ? QVariant(toTable(*view)) : QVariant();
                           }});
}

void VaultQueries::follow(VaultEvents &events, QueryClient &client) {
    auto *workspaceDelay = new QTimer(&client);
    workspaceDelay->setSingleShot(true);
    workspaceDelay->setInterval(300);
    QObject::connect(workspaceDelay, &QTimer::timeout, &client, [&client] { client.invalidate({"workspace"}); });
    // Changes since the last fetch are unknown.
    const auto everything = [&client, workspaceDelay] {
        workspaceDelay->stop();
        client.invalidate({});
    };
    QObject::connect(&events, &VaultEvents::ready, &client, everything);
    QObject::connect(&events, &VaultEvents::sourceChanged, &client,
                     [&client](const QString &path) { client.invalidate({"source", path}); });
    QObject::connect(&events, &VaultEvents::changed, &client,
                     [&client, workspaceDelay, everything](const std::optional<api::VaultChange> &change) {
                         if (!change) return everything();
                         for (const auto &[path, version] : change->upserted) {
                             client.setVersion({"file", path}, version.hash);
                             client.setVersion({"source", path}, version.hash);
                         }
                         for (const QString &path : change->removed) {
                             client.invalidate({"file", path});
                             client.invalidate({"source", path});
                         }
                         for (const auto &[id, hash] : change->views)
                             client.setVersion({"view", id}, hash);
                         for (const QString &id : change->removedViews)
                             client.invalidate({"view", id});
                         if (!change->views.empty() || !change->removedViews.empty()) client.invalidate({"views"});
                         if (!workspaceDelay->isActive()) workspaceDelay->start();
                     });
}
