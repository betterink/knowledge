#include "VaultQueries.h"
#include "MarkdownParser.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QLocale>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <algorithm>

namespace {

QString encoded(const QString &text, const QByteArray &kept = {}) {
    return QString::fromLatin1(QUrl::toPercentEncoding(text, kept));
}

} // namespace

QString VaultQueries::fileUrl(const QString &path) { return "v1/files/" + encoded(path, "/"); }

QString VaultQueries::pdfPageUrl(const QString &path, const QString &query) {
    return "v1/pdf-pages/" + encoded(path, "/") + '?' + query;
}

void VaultQueries::defineFiles(QueryClient &client) {
    client.define("file",
                  {[](const QStringList &key) { return fileUrl(key.value(1)); },
                   [](const QByteArray &body, QString *) {
                       const QString source = QString::fromUtf8(body);
                       return QVariantMap{
                           {"source", source},
                           {"hash", QString(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex())},
                           {"blocks", MarkdownParser::parse(source)},
                       };
                   }});
}

QVariantMap VaultQueries::toVariantMap(const std::map<QString, QString> &map) {
    QVariantMap values;
    for (const auto &[key, value] : map)
        values.insert(key, value);
    return values;
}

static QVariantMap toVariantMap(const std::map<QString, api::PdfPage> &pages) {
    QVariantMap values;
    for (const auto &[fileId, page] : pages) {
        QStringList sides;
        for (const int side : page.rect)
            sides << QString::number(side);
        const QString rect = sides.isEmpty() ? QString() : "&rect=" + sides.join(',');
        values.insert(fileId, QVariantMap{{"path", page.path}, {"query", QString("page=%1").arg(page.page) + rect}});
    }
    return values;
}

QString VaultQueries::drawingUrl(const QString &path) { return "v1/drawings/" + encoded(path, "/"); }

void VaultQueries::defineDrawings(QueryClient &client) {
    client.define("drawing", {[](const QStringList &key) { return drawingUrl(key.value(1)); },
                              [](const QByteArray &body, QString *error) {
                                  const auto drawing = api::parse<api::DrawingScene>(body, error);
                                  if (!drawing) return QVariant();
                                  return QVariant(QVariantMap{{"path", drawing->path},
                                                              {"hash", drawing->hash},
                                                              {"scene", drawing->scene},
                                                              {"images", toVariantMap(drawing->images)},
                                                              {"entries", toVariantMap(drawing->entries)},
                                                              {"pdfPages", ::toVariantMap(drawing->pdfPages)}});
                              },
                              {},
                              [](const QVariant &drawing) { return drawing.toMap()["hash"].toString(); }});
}

QString VaultQueries::libraryUrl(const QString &path) { return "v1/libraries/" + encoded(path, "/"); }

void VaultQueries::defineLibraries(QueryClient &client) {
    client.define("library", {[](const QStringList &key) { return libraryUrl(key.value(1)); },
                              [](const QByteArray &body, QString *error) {
                                  const auto file = api::parse<api::LibraryFile>(body, error);
                                  if (!file) return QVariant();
                                  return QVariant(QVariantMap{{"hash", file->hash}, {"library", file->library}});
                              },
                              {},
                              [](const QVariant &library) { return library.toMap()["hash"].toString(); }});
}

namespace {

QStringList toList(const std::vector<QString> &values) { return {values.begin(), values.end()}; }

QVariantMap toChanges(const api::NoteChanges &changes) {
    QVariantList transformations;
    for (const api::SourceTransformation &step : changes.transformations) {
        QVariantList splices;
        for (const api::OffsetSplice &splice : step.splices)
            splices << QVariantMap{{"start", splice.start}, {"end", splice.end}, {"length", splice.length}};
        transformations << QVariantMap{{"from", step.fromSourceHash},
                                       {"to", step.toSourceHash},
                                       {"splices", splices},
                                       {"applied", toList(step.appliedProposalIds)}};
    }
    return {{"hash", changes.sourceHash},
            {"transformations", transformations},
            {"unavailable", toList(changes.unavailableHashes)},
            {"conflicts", toList(changes.openConflictIds)}};
}

} // namespace

void VaultQueries::defineChanges(QueryClient &client) {
    client.define("changes", {[](const QStringList &key) {
                                  QStringList from;
                                  for (const QString &hash : key.mid(2))
                                      from << "from=" + encoded(hash);
                                  const QString url = "v1/changes/" + encoded(key.value(1), "/");
                                  return from.isEmpty() ? url : url + "?" + from.join("&");
                              },
                              [](const QByteArray &body, QString *error) {
                                  const auto changes = api::parse<api::NoteChanges>(body, error);
                                  return changes ? QVariant(toChanges(*changes)) : QVariant();
                              }});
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
                     [&client](const QString &path) { client.invalidate({"changes", path}); });
    QObject::connect(&events, &VaultEvents::changed, &client,
                     [&client, workspaceDelay, everything](const std::optional<api::VaultChange> &change) {
                         if (!change) return everything();
                         // Drawings hold the paths of other files.
                         const auto linked = [](const QString &path) { return !path.endsWith(".md"); };
                         if (std::any_of(change->upserted.begin(), change->upserted.end(),
                                         [&](const auto &file) { return linked(file.first); })
                             || std::any_of(change->removed.begin(), change->removed.end(), linked))
                             client.invalidate({"drawing"});
                         for (const auto &[path, version] : change->upserted) {
                             client.setVersion({"file", path}, version.hash);
                             client.setVersion({"drawing", path}, version.hash);
                             client.setVersion({"library", path}, version.hash);
                             client.invalidate({"changes", path});
                         }
                         for (const QString &path : change->removed) {
                             client.invalidate({"file", path});
                             client.invalidate({"drawing", path});
                             client.invalidate({"library", path});
                             client.invalidate({"changes", path});
                         }
                         for (const auto &[id, hash] : change->views)
                             client.setVersion({"view", id}, hash);
                         for (const QString &id : change->removedViews)
                             client.invalidate({"view", id});
                         if (!change->views.empty() || !change->removedViews.empty()) client.invalidate({"views"});
                         if (!workspaceDelay->isActive()) workspaceDelay->start();
                     });
}
