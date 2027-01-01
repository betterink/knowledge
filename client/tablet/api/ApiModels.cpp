// Generated from core's serializers by `./gradlew generateClientModels`. Do not edit.
#include "ApiModels.h"
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QStringList>

namespace api {
namespace {
struct Reader {
    QStringList path;
    QString error;
    bool fail(const QString &reason) {
        const QString at = path.join("");
        error = (at.startsWith('.') ? at.mid(1) : at.isEmpty() ? "$" : at) + ": " + reason;
        return false;
    }
};

bool read(Reader &r, const QJsonValue &json, QString &out) {
    if (!json.isString()) return r.fail("expected string");
    out = json.toString();
    return true;
}
bool read(Reader &r, const QJsonValue &json, bool &out) {
    if (!json.isBool()) return r.fail("expected boolean");
    out = json.toBool();
    return true;
}
bool read(Reader &r, const QJsonValue &json, double &out) {
    if (!json.isDouble()) return r.fail("expected number");
    out = json.toDouble();
    return true;
}
bool read(Reader &r, const QJsonValue &json, qint64 &out) {
    if (!json.isDouble() || json.toDouble() != double(json.toInteger())) return r.fail("expected integer");
    out = json.toInteger();
    return true;
}
bool read(Reader &r, const QJsonValue &json, int &out) {
    qint64 value = 0;
    if (!read(r, json, value)) return false;
    if (value != int(value)) return r.fail("integer out of range");
    out = int(value);
    return true;
}
template <typename T>
bool lookup(Reader &r, const QJsonValue &json, const std::map<QString, T> &values, T &out) {
    const auto found = values.find(json.toString());
    if (!json.isString()) return r.fail("expected string");
    if (found == values.end()) return r.fail("unknown value \"" + json.toString() + "\"");
    out = found->second;
    return true;
}

bool read(Reader &, const QJsonValue &, PairingReceipt &);
bool read(Reader &, const QJsonValue &, PairResponse &);
bool read(Reader &, const QJsonValue &, Workspace &);
bool read(Reader &, const QJsonValue &, Folder &);
bool read(Reader &, const QJsonValue &, Node &);
bool read(Reader &, const QJsonValue &, Attachment &);
bool read(Reader &, const QJsonValue &, FileFormat &);
bool read(Reader &, const QJsonValue &, Version &);
bool read(Reader &, const QJsonValue &, AttachmentMetadata &);
bool read(Reader &, const QJsonValue &, Animation &);
bool read(Reader &, const QJsonValue &, Document &);
bool read(Reader &, const QJsonValue &, Image &);
bool read(Reader &, const QJsonValue &, Plain &);
bool read(Reader &, const QJsonValue &, Unreadable &);
bool read(Reader &, const QJsonValue &, Video &);
bool read(Reader &, const QJsonValue &, Base &);
bool read(Reader &, const QJsonValue &, Diagram &);
bool read(Reader &, const QJsonValue &, Link &);
bool read(Reader &, const QJsonValue &, LinkKind &);
bool read(Reader &, const QJsonValue &, Page &);
bool read(Reader &, const QJsonValue &, PageReference &);
bool read(Reader &, const QJsonValue &, ConversionJob &);
bool read(Reader &, const QJsonValue &, ConversionGroupStatus &);
bool read(Reader &, const QJsonValue &, GroupOutcome &);
bool read(Reader &, const QJsonValue &, Ambiguous &);
bool read(Reader &, const QJsonValue &, Choice &);
bool read(Reader &, const QJsonValue &, Proposed &);
bool read(Reader &, const QJsonValue &, Splice &);
bool read(Reader &, const QJsonValue &, PreviewHunk &);
bool read(Reader &, const QJsonValue &, SourceBlock &);
bool read(Reader &, const QJsonValue &, Merged &);
bool read(Reader &, const QJsonValue &, Queued &);
bool read(Reader &, const QJsonValue &, Recognised &);
bool read(Reader &, const QJsonValue &, ReviewableEdit &);
bool read(Reader &, const QJsonValue &, Rejected &);
bool read(Reader &, const QJsonValue &, RejectionReason &);
bool read(Reader &, const QJsonValue &, Superseded &);
bool read(Reader &, const QJsonValue &, Unresolved &);
bool read(Reader &, const QJsonValue &, ApplicationReceipt &);
bool read(Reader &, const QJsonValue &, ProposalApplication &);
bool read(Reader &, const QJsonValue &, ProposalState &);
bool read(Reader &, const QJsonValue &, NoteChanges &);
bool read(Reader &, const QJsonValue &, SourceTransformation &);
bool read(Reader &, const QJsonValue &, OffsetSplice &);
bool read(Reader &, const QJsonValue &, MergeConflict &);
bool read(Reader &, const QJsonValue &, DrawingScene &);
bool read(Reader &, const QJsonValue &, PdfPage &);
bool read(Reader &, const QJsonValue &, LibraryFile &);
bool read(Reader &, const QJsonValue &, VaultIndex &);
bool read(Reader &, const QJsonValue &, VaultChange &);
bool read(Reader &, const QJsonValue &, Dataview &);
bool read(Reader &, const QJsonValue &, ViewRow &);
bool read(Reader &, const QJsonValue &, PropertyValue &);
bool read(Reader &, const QJsonValue &, BoolValue &);
bool read(Reader &, const QJsonValue &, DateValue &);
bool read(Reader &, const QJsonValue &, LinkValue &);
bool read(Reader &, const QJsonValue &, ListValue &);
bool read(Reader &, const QJsonValue &, NullValue &);
bool read(Reader &, const QJsonValue &, NumberValue &);
bool read(Reader &, const QJsonValue &, TextValue &);
bool read(Reader &, const QJsonValue &, ViewEntry &);
bool read(Reader &, const QJsonValue &, ConversionRequest &);
bool read(Reader &, const QJsonValue &, Action &);
bool read(Reader &, const QJsonValue &, ExplicitCommand &);
bool read(Reader &, const QJsonValue &, TargetCandidate &);
bool read(Reader &, const QJsonValue &, TargetKind &);
bool read(Reader &, const QJsonValue &, ContentRect &);
bool read(Reader &, const QJsonValue &, FrontmatterTarget &);
bool read(Reader &, const QJsonValue &, BlockKind &);
bool read(Reader &, const QJsonValue &, EditCommand &);
bool read(Reader &, const QJsonValue &, DeleteRange &);
bool read(Reader &, const QJsonValue &, MoveRange &);
bool read(Reader &, const QJsonValue &, ToggleTask &);
bool read(Reader &, const QJsonValue &, InkGroup &);
bool read(Reader &, const QJsonValue &, Stroke &);
bool read(Reader &, const QJsonValue &, PenSample &);
bool read(Reader &, const QJsonValue &, CaptureFrame &);
bool read(Reader &, const QJsonValue &, PngImage &);
bool read(Reader &, const QJsonValue &, ApplyRequest &);
bool read(Reader &, const QJsonValue &, ConflictResolution &);
bool read(Reader &, const QJsonValue &, ResolutionChoice &);
bool read(Reader &, const QJsonValue &, DrawingSave &);
bool read(Reader &, const QJsonValue &, LibrarySave &);
bool read(Reader &, const QJsonValue &, CreatePairingRequest &);
bool read(Reader &, const QJsonValue &, PairingDevice &);
bool read(Reader &, const QJsonValue &, RedeemPairingCode &);
template <typename T> struct IsOptional : std::false_type {};
template <typename T> struct IsOptional<std::optional<T>> : std::true_type {};

template <typename T> bool read(Reader &r, const QJsonValue &json, std::optional<T> &out) {
    if (json.isNull() || json.isUndefined()) { out.reset(); return true; }
    out.emplace();
    return read(r, json, *out);
}
template <typename T> bool read(Reader &r, const QJsonValue &json, std::vector<T> &out) {
    if (!json.isArray()) return r.fail("expected array");
    const QJsonArray array = json.toArray();
    out.resize(array.size());
    for (qsizetype i = 0; i < array.size(); ++i) {
        r.path.append(QString("[%1]").arg(i));
        if (!read(r, array[i], out[i])) return false;
        r.path.removeLast();
    }
    return true;
}
template <typename T> bool read(Reader &r, const QJsonValue &json, std::map<QString, T> &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        r.path.append("[\"" + it.key() + "\"]");
        if (!read(r, it.value(), out[it.key()])) return false;
        r.path.removeLast();
    }
    return true;
}
template <typename T> bool field(Reader &r, const QJsonObject &object, const char *name, T &out) {
    r.path.append(QString(".") + name);
    if (!object.contains(QLatin1String(name)) && !IsOptional<T>::value) return r.fail("missing");
    if (!read(r, object.value(QLatin1String(name)), out)) return false;
    r.path.removeLast();
    return true;
}
// Absent from a sender older than the field, as in a cached body.
template <typename T> bool collection(Reader &r, const QJsonObject &object, const char *name, T &out) {
    return !object.contains(QLatin1String(name)) || field(r, object, name, out);
}
template <typename Subtype, typename Sealed> bool readAs(Reader &r, const QJsonValue &json, Sealed &out) {
    Subtype value;
    if (!read(r, json, value)) return false;
    out = std::move(value);
    return true;
}

bool read(Reader &r, const QJsonValue &json, PairingReceipt &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "request_id", out.request_id)
        && field(r, object, "expires_at", out.expires_at);
}

bool read(Reader &r, const QJsonValue &json, PairResponse &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "instance_id", out.instance_id)
        && field(r, object, "device_id", out.device_id)
        && field(r, object, "token", out.token);
}

bool read(Reader &r, const QJsonValue &json, Workspace &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "name", out.name)
        && field(r, object, "root", out.root);
}

bool read(Reader &r, const QJsonValue &json, Folder &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "name", out.name)
        && field(r, object, "parent", out.parent)
        && field(r, object, "children", out.children)
        && field(r, object, "folderNote", out.folderNote)
        && field(r, object, "format", out.format);
}

bool read(Reader &r, const QJsonValue &json, Node &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, Node &);
    static const std::map<QString, Read> kinds{
        {"attachment", [](Reader &r, const QJsonValue &json, Node &out) { return readAs<Attachment>(r, json, out); }},
        {"base", [](Reader &r, const QJsonValue &json, Node &out) { return readAs<Base>(r, json, out); }},
        {"diagram", [](Reader &r, const QJsonValue &json, Node &out) { return readAs<Diagram>(r, json, out); }},
        {"folder", [](Reader &r, const QJsonValue &json, Node &out) { return readAs<Folder>(r, json, out); }},
        {"page", [](Reader &r, const QJsonValue &json, Node &out) { return readAs<Page>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, Attachment &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "name", out.name)
        && field(r, object, "parent", out.parent)
        && field(r, object, "format", out.format)
        && field(r, object, "version", out.version)
        && field(r, object, "metadata", out.metadata);
}

bool read(Reader &r, const QJsonValue &json, FileFormat &out) {
    static const std::map<QString, FileFormat> values{
        {"FOLDER", FileFormat::FOLDER},
        {"MARKDOWN", FileFormat::MARKDOWN},
        {"EXCALIDRAW", FileFormat::EXCALIDRAW},
        {"EXCALIDRAW_LIBRARY", FileFormat::EXCALIDRAW_LIBRARY},
        {"CANVAS", FileFormat::CANVAS},
        {"BASE", FileFormat::BASE},
        {"PDF", FileFormat::PDF},
        {"EPUB", FileFormat::EPUB},
        {"IMAGE_JPG", FileFormat::IMAGE_JPG},
        {"IMAGE_PNG", FileFormat::IMAGE_PNG},
        {"IMAGE_GIF", FileFormat::IMAGE_GIF},
        {"IMAGE_WEBP", FileFormat::IMAGE_WEBP},
        {"IMAGE_SVG", FileFormat::IMAGE_SVG},
        {"VIDEO_MP4", FileFormat::VIDEO_MP4},
        {"VIDEO_MOV", FileFormat::VIDEO_MOV},
        {"VIDEO_WEBM", FileFormat::VIDEO_WEBM},
        {"UNKNOWN", FileFormat::UNKNOWN},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, Version &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "id", out.id)
        && field(r, object, "hash", out.hash)
        && field(r, object, "size", out.size)
        && field(r, object, "modified", out.modified);
}

bool read(Reader &r, const QJsonValue &json, AttachmentMetadata &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, AttachmentMetadata &);
    static const std::map<QString, Read> kinds{
        {"animation", [](Reader &r, const QJsonValue &json, AttachmentMetadata &out) { return readAs<Animation>(r, json, out); }},
        {"document", [](Reader &r, const QJsonValue &json, AttachmentMetadata &out) { return readAs<Document>(r, json, out); }},
        {"image", [](Reader &r, const QJsonValue &json, AttachmentMetadata &out) { return readAs<Image>(r, json, out); }},
        {"plain", [](Reader &r, const QJsonValue &json, AttachmentMetadata &out) { return readAs<Plain>(r, json, out); }},
        {"unreadable", [](Reader &r, const QJsonValue &json, AttachmentMetadata &out) { return readAs<Unreadable>(r, json, out); }},
        {"video", [](Reader &r, const QJsonValue &json, AttachmentMetadata &out) { return readAs<Video>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, Animation &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "width", out.width)
        && field(r, object, "height", out.height)
        && field(r, object, "frames", out.frames);
}

bool read(Reader &r, const QJsonValue &json, Document &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "pages", out.pages);
}

bool read(Reader &r, const QJsonValue &json, Image &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "width", out.width)
        && field(r, object, "height", out.height);
}

bool read(Reader &r, const QJsonValue &json, Plain &) {
    return json.isObject() || r.fail("expected object");
}

bool read(Reader &r, const QJsonValue &json, Unreadable &) {
    return json.isObject() || r.fail("expected object");
}

bool read(Reader &r, const QJsonValue &json, Video &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "width", out.width)
        && field(r, object, "height", out.height)
        && field(r, object, "frames", out.frames);
}

bool read(Reader &r, const QJsonValue &json, Base &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "name", out.name)
        && field(r, object, "parent", out.parent)
        && field(r, object, "version", out.version)
        && field(r, object, "format", out.format);
}

bool read(Reader &r, const QJsonValue &json, Diagram &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "name", out.name)
        && field(r, object, "parent", out.parent)
        && field(r, object, "version", out.version)
        && field(r, object, "links", out.links)
        && field(r, object, "format", out.format);
}

bool read(Reader &r, const QJsonValue &json, Link &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "source", out.source)
        && field(r, object, "target", out.target)
        && field(r, object, "raw", out.raw)
        && field(r, object, "subpath", out.subpath)
        && field(r, object, "alias", out.alias)
        && field(r, object, "kind", out.kind)
        && field(r, object, "start", out.start)
        && field(r, object, "end", out.end);
}

bool read(Reader &r, const QJsonValue &json, LinkKind &out) {
    static const std::map<QString, LinkKind> values{
        {"LINK", LinkKind::LINK},
        {"EMBED", LinkKind::EMBED},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, Page &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "name", out.name)
        && field(r, object, "parent", out.parent)
        && field(r, object, "version", out.version)
        && field(r, object, "title", out.title)
        && field(r, object, "links", out.links)
        && field(r, object, "format", out.format);
}

bool read(Reader &r, const QJsonValue &json, PageReference &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "name", out.name)
        && field(r, object, "version", out.version);
}

bool read(Reader &r, const QJsonValue &json, ConversionJob &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "jobId", out.jobId)
        && field(r, object, "requestId", out.requestId)
        && field(r, object, "groups", out.groups);
}

bool read(Reader &r, const QJsonValue &json, ConversionGroupStatus &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "groupId", out.groupId)
        && field(r, object, "revision", out.revision)
        && field(r, object, "outcome", out.outcome);
}

bool read(Reader &r, const QJsonValue &json, GroupOutcome &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, GroupOutcome &);
    static const std::map<QString, Read> kinds{
        {"ambiguous", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Ambiguous>(r, json, out); }},
        {"merged", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Merged>(r, json, out); }},
        {"proposed", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Proposed>(r, json, out); }},
        {"queued", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Queued>(r, json, out); }},
        {"recognised", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Recognised>(r, json, out); }},
        {"rejected", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Rejected>(r, json, out); }},
        {"superseded", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Superseded>(r, json, out); }},
        {"unresolved", [](Reader &r, const QJsonValue &json, GroupOutcome &out) { return readAs<Unresolved>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, Ambiguous &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "editId", out.editId)
        && field(r, object, "choices", out.choices);
}

bool read(Reader &r, const QJsonValue &json, Choice &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "label", out.label)
        && field(r, object, "proposal", out.proposal);
}

bool read(Reader &r, const QJsonValue &json, Proposed &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "proposalId", out.proposalId)
        && field(r, object, "baseSourceHash", out.baseSourceHash)
        && field(r, object, "strokeIds", out.strokeIds)
        && field(r, object, "splices", out.splices)
        && field(r, object, "resultHash", out.resultHash)
        && field(r, object, "hunks", out.hunks)
        && field(r, object, "position", out.position);
}

bool read(Reader &r, const QJsonValue &json, Splice &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "start", out.start)
        && field(r, object, "end", out.end)
        && field(r, object, "text", out.text);
}

bool read(Reader &r, const QJsonValue &json, PreviewHunk &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "startLine", out.startLine)
        && field(r, object, "before", out.before)
        && field(r, object, "after", out.after)
        && field(r, object, "blocks", out.blocks);
}

bool read(Reader &r, const QJsonValue &json, SourceBlock &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "type", out.type)
        && field(r, object, "start", out.start)
        && field(r, object, "end", out.end);
}

bool read(Reader &r, const QJsonValue &json, Merged &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "groupId", out.groupId);
}

bool read(Reader &r, const QJsonValue &json, Queued &) {
    return json.isObject() || r.fail("expected object");
}

bool read(Reader &r, const QJsonValue &json, Recognised &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "recognitionId", out.recognitionId)
        && field(r, object, "edits", out.edits)
        && field(r, object, "unresolvedStrokeIds", out.unresolvedStrokeIds);
}

bool read(Reader &r, const QJsonValue &json, ReviewableEdit &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, ReviewableEdit &);
    static const std::map<QString, Read> kinds{
        {"ambiguous", [](Reader &r, const QJsonValue &json, ReviewableEdit &out) { return readAs<Ambiguous>(r, json, out); }},
        {"proposed", [](Reader &r, const QJsonValue &json, ReviewableEdit &out) { return readAs<Proposed>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, Rejected &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "reason", out.reason);
}

bool read(Reader &r, const QJsonValue &json, RejectionReason &out) {
    static const std::map<QString, RejectionReason> values{
        {"unsupported_target", RejectionReason::unsupported_target},
        {"incompatible_operation", RejectionReason::incompatible_operation},
        {"unknown_candidate", RejectionReason::unknown_candidate},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, Superseded &) {
    return json.isObject() || r.fail("expected object");
}

bool read(Reader &r, const QJsonValue &json, Unresolved &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "strokeIds", out.strokeIds);
}

bool read(Reader &r, const QJsonValue &json, ApplicationReceipt &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "applicationId", out.applicationId)
        && field(r, object, "proposals", out.proposals)
        && field(r, object, "resultingSourceHash", out.resultingSourceHash);
}

bool read(Reader &r, const QJsonValue &json, ProposalApplication &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "proposalId", out.proposalId)
        && field(r, object, "state", out.state)
        && field(r, object, "retiredStrokeIds", out.retiredStrokeIds)
        && field(r, object, "conflictId", out.conflictId);
}

bool read(Reader &r, const QJsonValue &json, ProposalState &out) {
    static const std::map<QString, ProposalState> values{
        {"pending", ProposalState::pending},
        {"confirmed", ProposalState::confirmed},
        {"applied", ProposalState::applied},
        {"spent", ProposalState::spent},
        {"stale", ProposalState::stale},
        {"conflict", ProposalState::conflict},
        {"dismissed", ProposalState::dismissed},
        {"superseded", ProposalState::superseded},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, NoteChanges &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "sourceHash", out.sourceHash)
        && field(r, object, "transformations", out.transformations)
        && field(r, object, "unavailableHashes", out.unavailableHashes)
        && field(r, object, "openConflictIds", out.openConflictIds);
}

bool read(Reader &r, const QJsonValue &json, SourceTransformation &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "fromSourceHash", out.fromSourceHash)
        && field(r, object, "toSourceHash", out.toSourceHash)
        && field(r, object, "splices", out.splices)
        && field(r, object, "appliedProposalIds", out.appliedProposalIds);
}

bool read(Reader &r, const QJsonValue &json, OffsetSplice &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "start", out.start)
        && field(r, object, "end", out.end)
        && field(r, object, "length", out.length);
}

bool read(Reader &r, const QJsonValue &json, MergeConflict &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "id", out.id)
        && field(r, object, "notePath", out.notePath)
        && field(r, object, "currentHash", out.currentHash)
        && field(r, object, "baseExcerpt", out.baseExcerpt)
        && field(r, object, "currentExcerpt", out.currentExcerpt)
        && field(r, object, "proposedExcerpt", out.proposedExcerpt);
}

bool read(Reader &r, const QJsonValue &json, DrawingScene &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "hash", out.hash)
        && field(r, object, "scene", out.scene)
        && collection(r, object, "images", out.images)
        && collection(r, object, "entries", out.entries)
        && collection(r, object, "pdfPages", out.pdfPages);
}

bool read(Reader &r, const QJsonValue &json, PdfPage &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "page", out.page)
        && collection(r, object, "rect", out.rect);
}

bool read(Reader &r, const QJsonValue &json, LibraryFile &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "hash", out.hash)
        && field(r, object, "library", out.library);
}

bool read(Reader &r, const QJsonValue &json, VaultIndex &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "folders", out.folders)
        && field(r, object, "files", out.files)
        && field(r, object, "revision", out.revision);
}

bool read(Reader &r, const QJsonValue &json, VaultChange &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "revision", out.revision)
        && field(r, object, "upserted", out.upserted)
        && field(r, object, "removed", out.removed)
        && field(r, object, "folders", out.folders)
        && field(r, object, "views", out.views)
        && field(r, object, "removedViews", out.removedViews);
}

bool read(Reader &r, const QJsonValue &json, Dataview &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "id", out.id)
        && field(r, object, "host", out.host)
        && field(r, object, "raw", out.raw)
        && field(r, object, "base", out.base)
        && field(r, object, "view", out.view)
        && field(r, object, "columns", out.columns)
        && field(r, object, "rows", out.rows)
        && field(r, object, "resultHash", out.resultHash)
        && field(r, object, "error", out.error);
}

bool read(Reader &r, const QJsonValue &json, ViewRow &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "path", out.path)
        && field(r, object, "values", out.values)
        && field(r, object, "group", out.group);
}

bool read(Reader &r, const QJsonValue &json, PropertyValue &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, PropertyValue &);
    static const std::map<QString, Read> kinds{
        {"boolValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<BoolValue>(r, json, out); }},
        {"dateValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<DateValue>(r, json, out); }},
        {"linkValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<LinkValue>(r, json, out); }},
        {"listValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<ListValue>(r, json, out); }},
        {"nullValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<NullValue>(r, json, out); }},
        {"numberValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<NumberValue>(r, json, out); }},
        {"textValue", [](Reader &r, const QJsonValue &json, PropertyValue &out) { return readAs<TextValue>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, BoolValue &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "value", out.value);
}

bool read(Reader &r, const QJsonValue &json, DateValue &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "value", out.value);
}

bool read(Reader &r, const QJsonValue &json, LinkValue &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "raw", out.raw);
}

bool read(Reader &r, const QJsonValue &json, ListValue &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "items", out.items);
}

bool read(Reader &r, const QJsonValue &json, NullValue &) {
    return json.isObject() || r.fail("expected object");
}

bool read(Reader &r, const QJsonValue &json, NumberValue &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "value", out.value);
}

bool read(Reader &r, const QJsonValue &json, TextValue &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "value", out.value);
}

bool read(Reader &r, const QJsonValue &json, ViewEntry &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "id", out.id)
        && field(r, object, "host", out.host)
        && field(r, object, "raw", out.raw)
        && field(r, object, "hash", out.hash);
}

bool read(Reader &r, const QJsonValue &json, ConversionRequest &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "requestId", out.requestId)
        && field(r, object, "notePath", out.notePath)
        && field(r, object, "baseSourceHash", out.baseSourceHash)
        && field(r, object, "actions", out.actions);
}

bool read(Reader &r, const QJsonValue &json, Action &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, Action &);
    static const std::map<QString, Read> kinds{
        {"explicit_command", [](Reader &r, const QJsonValue &json, Action &out) { return readAs<ExplicitCommand>(r, json, out); }},
        {"ink_group", [](Reader &r, const QJsonValue &json, Action &out) { return readAs<InkGroup>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, ExplicitCommand &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "groupId", out.groupId)
        && field(r, object, "revision", out.revision)
        && field(r, object, "candidates", out.candidates)
        && field(r, object, "command", out.command);
}

bool read(Reader &r, const QJsonValue &json, TargetCandidate &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "id", out.id)
        && field(r, object, "blockId", out.blockId)
        && field(r, object, "kind", out.kind)
        && field(r, object, "start", out.start)
        && field(r, object, "end", out.end)
        && field(r, object, "markdown", out.markdown)
        && field(r, object, "bounds", out.bounds)
        && field(r, object, "frontmatterTarget", out.frontmatterTarget)
        && field(r, object, "blockKind", out.blockKind);
}

bool read(Reader &r, const QJsonValue &json, TargetKind &out) {
    static const std::map<QString, TargetKind> values{
        {"WORD", TargetKind::WORD},
        {"RANGE", TargetKind::RANGE},
        {"GAP", TargetKind::GAP},
        {"TASK_BOX", TargetKind::TASK_BOX},
        {"BLOCK", TargetKind::BLOCK},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, ContentRect &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "x", out.x)
        && field(r, object, "y", out.y)
        && field(r, object, "width", out.width)
        && field(r, object, "height", out.height);
}

bool read(Reader &r, const QJsonValue &json, FrontmatterTarget &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "notePath", out.notePath)
        && field(r, object, "baseSourceHash", out.baseSourceHash)
        && field(r, object, "propertyKey", out.propertyKey);
}

bool read(Reader &r, const QJsonValue &json, BlockKind &out) {
    static const std::map<QString, BlockKind> values{
        {"HEADING", BlockKind::HEADING},
        {"PARAGRAPH", BlockKind::PARAGRAPH},
        {"LIST_ITEM", BlockKind::LIST_ITEM},
        {"TASK", BlockKind::TASK},
        {"QUOTE", BlockKind::QUOTE},
        {"CALLOUT", BlockKind::CALLOUT},
        {"CODE_BLOCK", BlockKind::CODE_BLOCK},
        {"TABLE", BlockKind::TABLE},
        {"THEMATIC_BREAK", BlockKind::THEMATIC_BREAK},
        {"EMBED", BlockKind::EMBED},
        {"UNSUPPORTED", BlockKind::UNSUPPORTED},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, EditCommand &out) {
    using Read = bool (*)(Reader &, const QJsonValue &, EditCommand &);
    static const std::map<QString, Read> kinds{
        {"delete_range", [](Reader &r, const QJsonValue &json, EditCommand &out) { return readAs<DeleteRange>(r, json, out); }},
        {"move_range", [](Reader &r, const QJsonValue &json, EditCommand &out) { return readAs<MoveRange>(r, json, out); }},
        {"toggle_task", [](Reader &r, const QJsonValue &json, EditCommand &out) { return readAs<ToggleTask>(r, json, out); }},
    };
    if (!json.isObject()) return r.fail("expected object");
    Read reader = nullptr;
    r.path.append(".kind");
    if (!lookup(r, json.toObject().value("kind"), kinds, reader)) return false;
    r.path.removeLast();
    return reader(r, json, out);
}

bool read(Reader &r, const QJsonValue &json, DeleteRange &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "targetId", out.targetId);
}

bool read(Reader &r, const QJsonValue &json, MoveRange &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "targetId", out.targetId)
        && field(r, object, "destinationGapId", out.destinationGapId);
}

bool read(Reader &r, const QJsonValue &json, ToggleTask &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "targetId", out.targetId);
}

bool read(Reader &r, const QJsonValue &json, InkGroup &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "groupId", out.groupId)
        && field(r, object, "revision", out.revision)
        && field(r, object, "candidates", out.candidates)
        && field(r, object, "strokes", out.strokes)
        && field(r, object, "capture", out.capture);
}

bool read(Reader &r, const QJsonValue &json, Stroke &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "id", out.id)
        && field(r, object, "samples", out.samples);
}

bool read(Reader &r, const QJsonValue &json, PenSample &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "x", out.x)
        && field(r, object, "y", out.y)
        && field(r, object, "elapsedMs", out.elapsedMs)
        && field(r, object, "pressure", out.pressure);
}

bool read(Reader &r, const QJsonValue &json, CaptureFrame &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "region", out.region)
        && field(r, object, "pixelsPerUnit", out.pixelsPerUnit)
        && field(r, object, "inkCrop", out.inkCrop)
        && field(r, object, "pageCrop", out.pageCrop);
}

bool read(Reader &r, const QJsonValue &json, PngImage &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "pngBase64", out.pngBase64);
}

bool read(Reader &r, const QJsonValue &json, ApplyRequest &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "requestId", out.requestId)
        && field(r, object, "notePath", out.notePath)
        && field(r, object, "proposalIds", out.proposalIds);
}

bool read(Reader &r, const QJsonValue &json, ConflictResolution &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "requestId", out.requestId)
        && field(r, object, "reviewedHash", out.reviewedHash)
        && field(r, object, "choice", out.choice)
        && field(r, object, "editedReplacement", out.editedReplacement);
}

bool read(Reader &r, const QJsonValue &json, ResolutionChoice &out) {
    static const std::map<QString, ResolutionChoice> values{
        {"keep_current", ResolutionChoice::keep_current},
        {"apply_mine", ResolutionChoice::apply_mine},
        {"edit", ResolutionChoice::edit},
    };
    return lookup(r, json, values, out);
}

bool read(Reader &r, const QJsonValue &json, DrawingSave &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "requestId", out.requestId)
        && field(r, object, "baseHash", out.baseHash)
        && field(r, object, "scene", out.scene)
        && collection(r, object, "images", out.images)
        && collection(r, object, "entries", out.entries);
}

bool read(Reader &r, const QJsonValue &json, LibrarySave &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "baseHash", out.baseHash)
        && field(r, object, "library", out.library);
}

bool read(Reader &r, const QJsonValue &json, CreatePairingRequest &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "device", out.device);
}

bool read(Reader &r, const QJsonValue &json, PairingDevice &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "name", out.name)
        && field(r, object, "info", out.info);
}

bool read(Reader &r, const QJsonValue &json, RedeemPairingCode &out) {
    if (!json.isObject()) return r.fail("expected object");
    const QJsonObject object = json.toObject();
    return field(r, object, "code", out.code)
        && field(r, object, "device", out.device)
        && field(r, object, "request_id", out.request_id);
}
QJsonValue write(const ConversionRequest &);
QJsonValue write(const Action &);
QJsonValue write(const ExplicitCommand &);
QJsonValue write(const TargetCandidate &);
QJsonValue write(const TargetKind &);
QJsonValue write(const ContentRect &);
QJsonValue write(const FrontmatterTarget &);
QJsonValue write(const BlockKind &);
QJsonValue write(const EditCommand &);
QJsonValue write(const DeleteRange &);
QJsonValue write(const MoveRange &);
QJsonValue write(const ToggleTask &);
QJsonValue write(const InkGroup &);
QJsonValue write(const Stroke &);
QJsonValue write(const PenSample &);
QJsonValue write(const CaptureFrame &);
QJsonValue write(const PngImage &);
QJsonValue write(const ApplyRequest &);
QJsonValue write(const ConflictResolution &);
QJsonValue write(const ResolutionChoice &);
QJsonValue write(const DrawingSave &);
QJsonValue write(const LibrarySave &);
QJsonValue write(const CreatePairingRequest &);
QJsonValue write(const PairingDevice &);
QJsonValue write(const RedeemPairingCode &);
QJsonValue write(const QString &value) { return value; }
QJsonObject write(const std::map<QString, QString> &values) {
    QJsonObject object;
    for (const auto &[key, value] : values) object.insert(key, value);
    return object;
}
template <typename T> QJsonValue write(const std::optional<T> &value) {
    return value ? write(*value) : QJsonValue(QJsonValue::Null);
}
template <typename T> QJsonArray write(const std::vector<T> &values) {
    QJsonArray array;
    for (const auto &value : values) array.append(write(value));
    return array;
}
QJsonValue write(const ConversionRequest &value) {
    return QJsonObject{
        {"requestId", value.requestId},
        {"notePath", value.notePath},
        {"baseSourceHash", value.baseSourceHash},
        {"actions", write(value.actions)},
    };
}
QJsonValue write(const Action &value) {
    return std::visit([](const auto &item) { return write(item); }, value);
}
QJsonValue write(const ExplicitCommand &value) {
    return QJsonObject{
        {"kind", "explicit_command"},
        {"groupId", value.groupId},
        {"revision", value.revision},
        {"candidates", write(value.candidates)},
        {"command", write(value.command)},
    };
}
QJsonValue write(const TargetCandidate &value) {
    return QJsonObject{
        {"id", value.id},
        {"blockId", value.blockId},
        {"kind", write(value.kind)},
        {"start", value.start},
        {"end", value.end},
        {"markdown", value.markdown},
        {"bounds", write(value.bounds)},
        {"frontmatterTarget", write(value.frontmatterTarget)},
        {"blockKind", write(value.blockKind)},
    };
}
QJsonValue write(const TargetKind &value) {
    switch (value) {
    case TargetKind::WORD: return QStringLiteral("WORD");
    case TargetKind::RANGE: return QStringLiteral("RANGE");
    case TargetKind::GAP: return QStringLiteral("GAP");
    case TargetKind::TASK_BOX: return QStringLiteral("TASK_BOX");
    case TargetKind::BLOCK: return QStringLiteral("BLOCK");
    }
    Q_UNREACHABLE();
}
QJsonValue write(const ContentRect &value) {
    return QJsonObject{
        {"x", value.x},
        {"y", value.y},
        {"width", value.width},
        {"height", value.height},
    };
}
QJsonValue write(const FrontmatterTarget &value) {
    return QJsonObject{
        {"notePath", value.notePath},
        {"baseSourceHash", value.baseSourceHash},
        {"propertyKey", value.propertyKey},
    };
}
QJsonValue write(const BlockKind &value) {
    switch (value) {
    case BlockKind::HEADING: return QStringLiteral("HEADING");
    case BlockKind::PARAGRAPH: return QStringLiteral("PARAGRAPH");
    case BlockKind::LIST_ITEM: return QStringLiteral("LIST_ITEM");
    case BlockKind::TASK: return QStringLiteral("TASK");
    case BlockKind::QUOTE: return QStringLiteral("QUOTE");
    case BlockKind::CALLOUT: return QStringLiteral("CALLOUT");
    case BlockKind::CODE_BLOCK: return QStringLiteral("CODE_BLOCK");
    case BlockKind::TABLE: return QStringLiteral("TABLE");
    case BlockKind::THEMATIC_BREAK: return QStringLiteral("THEMATIC_BREAK");
    case BlockKind::EMBED: return QStringLiteral("EMBED");
    case BlockKind::UNSUPPORTED: return QStringLiteral("UNSUPPORTED");
    }
    Q_UNREACHABLE();
}
QJsonValue write(const EditCommand &value) {
    return std::visit([](const auto &item) { return write(item); }, value);
}
QJsonValue write(const DeleteRange &value) {
    return QJsonObject{
        {"kind", "delete_range"},
        {"targetId", value.targetId},
    };
}
QJsonValue write(const MoveRange &value) {
    return QJsonObject{
        {"kind", "move_range"},
        {"targetId", value.targetId},
        {"destinationGapId", value.destinationGapId},
    };
}
QJsonValue write(const ToggleTask &value) {
    return QJsonObject{
        {"kind", "toggle_task"},
        {"targetId", value.targetId},
    };
}
QJsonValue write(const InkGroup &value) {
    return QJsonObject{
        {"kind", "ink_group"},
        {"groupId", value.groupId},
        {"revision", value.revision},
        {"candidates", write(value.candidates)},
        {"strokes", write(value.strokes)},
        {"capture", write(value.capture)},
    };
}
QJsonValue write(const Stroke &value) {
    return QJsonObject{
        {"id", value.id},
        {"samples", write(value.samples)},
    };
}
QJsonValue write(const PenSample &value) {
    return QJsonObject{
        {"x", value.x},
        {"y", value.y},
        {"elapsedMs", value.elapsedMs},
        {"pressure", value.pressure},
    };
}
QJsonValue write(const CaptureFrame &value) {
    return QJsonObject{
        {"region", write(value.region)},
        {"pixelsPerUnit", value.pixelsPerUnit},
        {"inkCrop", write(value.inkCrop)},
        {"pageCrop", write(value.pageCrop)},
    };
}
QJsonValue write(const PngImage &value) {
    return QJsonObject{
        {"pngBase64", value.pngBase64},
    };
}
QJsonValue write(const ApplyRequest &value) {
    return QJsonObject{
        {"requestId", value.requestId},
        {"notePath", value.notePath},
        {"proposalIds", write(value.proposalIds)},
    };
}
QJsonValue write(const ConflictResolution &value) {
    return QJsonObject{
        {"requestId", value.requestId},
        {"reviewedHash", value.reviewedHash},
        {"choice", write(value.choice)},
        {"editedReplacement", value.editedReplacement ? QJsonValue(*value.editedReplacement) : QJsonValue(QJsonValue::Null)},
    };
}
QJsonValue write(const ResolutionChoice &value) {
    switch (value) {
    case ResolutionChoice::keep_current: return QStringLiteral("keep_current");
    case ResolutionChoice::apply_mine: return QStringLiteral("apply_mine");
    case ResolutionChoice::edit: return QStringLiteral("edit");
    }
    Q_UNREACHABLE();
}
QJsonValue write(const DrawingSave &value) {
    return QJsonObject{
        {"requestId", value.requestId},
        {"baseHash", value.baseHash ? QJsonValue(*value.baseHash) : QJsonValue(QJsonValue::Null)},
        {"scene", value.scene},
        {"images", write(value.images)},
        {"entries", write(value.entries)},
    };
}
QJsonValue write(const LibrarySave &value) {
    return QJsonObject{
        {"baseHash", value.baseHash ? QJsonValue(*value.baseHash) : QJsonValue(QJsonValue::Null)},
        {"library", value.library},
    };
}
QJsonValue write(const CreatePairingRequest &value) {
    return QJsonObject{
        {"device", write(value.device)},
    };
}
QJsonValue write(const PairingDevice &value) {
    return QJsonObject{
        {"name", value.name},
        {"info", value.info},
    };
}
QJsonValue write(const RedeemPairingCode &value) {
    return QJsonObject{
        {"code", value.code},
        {"device", write(value.device)},
        {"request_id", value.request_id ? QJsonValue(*value.request_id) : QJsonValue(QJsonValue::Null)},
    };
}
} // namespace
QByteArray encode(const ConversionRequest &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}
QByteArray encode(const ApplyRequest &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}
QByteArray encode(const ConflictResolution &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}
QByteArray encode(const DrawingSave &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}
QByteArray encode(const LibrarySave &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}
QByteArray encode(const CreatePairingRequest &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}
QByteArray encode(const RedeemPairingCode &request) {
    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);
}

template <typename T> std::optional<T> parse(const QByteArray &json, QString *error) {
    QJsonParseError syntax;
    const QJsonDocument document = QJsonDocument::fromJson(json, &syntax);
    Reader reader;
    T value;
    if (syntax.error != QJsonParseError::NoError) reader.fail(syntax.errorString());
    else if (read(reader, document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object()), value))
        return value;
    if (error) *error = reader.error;
    return std::nullopt;
}
template std::optional<PairingReceipt> parse<PairingReceipt>(const QByteArray &, QString *);
template std::optional<PairResponse> parse<PairResponse>(const QByteArray &, QString *);
template std::optional<Workspace> parse<Workspace>(const QByteArray &, QString *);
template std::optional<ConversionJob> parse<ConversionJob>(const QByteArray &, QString *);
template std::optional<ApplicationReceipt> parse<ApplicationReceipt>(const QByteArray &, QString *);
template std::optional<NoteChanges> parse<NoteChanges>(const QByteArray &, QString *);
template std::optional<MergeConflict> parse<MergeConflict>(const QByteArray &, QString *);
template std::optional<DrawingScene> parse<DrawingScene>(const QByteArray &, QString *);
template std::optional<LibraryFile> parse<LibraryFile>(const QByteArray &, QString *);
template std::optional<VaultIndex> parse<VaultIndex>(const QByteArray &, QString *);
template std::optional<VaultChange> parse<VaultChange>(const QByteArray &, QString *);
template std::optional<Dataview> parse<Dataview>(const QByteArray &, QString *);
template std::optional<std::vector<ViewEntry>> parse<std::vector<ViewEntry>>(const QByteArray &, QString *);
template std::optional<ConversionRequest> parse<ConversionRequest>(const QByteArray &, QString *);
template std::optional<ApplyRequest> parse<ApplyRequest>(const QByteArray &, QString *);
template std::optional<ConflictResolution> parse<ConflictResolution>(const QByteArray &, QString *);
template std::optional<DrawingSave> parse<DrawingSave>(const QByteArray &, QString *);
template std::optional<LibrarySave> parse<LibrarySave>(const QByteArray &, QString *);
template std::optional<CreatePairingRequest> parse<CreatePairingRequest>(const QByteArray &, QString *);
template std::optional<RedeemPairingCode> parse<RedeemPairingCode>(const QByteArray &, QString *);
}
