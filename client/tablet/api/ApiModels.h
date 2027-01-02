// Generated from core's serializers by `./gradlew generateClientModels`. Do not edit.
#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <map>
#include <optional>
#include <variant>
#include <vector>

namespace api {
enum class FileFormat { FOLDER, MARKDOWN, EXCALIDRAW, EXCALIDRAW_LIBRARY, CANVAS, BASE, PDF, EPUB, IMAGE_JPG, IMAGE_PNG, IMAGE_GIF, IMAGE_WEBP, IMAGE_SVG, VIDEO_MP4, VIDEO_MOV, VIDEO_WEBM, UNKNOWN };
enum class LinkKind { LINK, EMBED };
enum class RejectionReason { unsupported_target, incompatible_operation, unknown_candidate };
enum class ProposalState { pending, confirmed, applied, spent, stale, conflict, dismissed, superseded };
enum class TargetKind { WORD, RANGE, GAP, TASK_BOX, BLOCK };
enum class BlockKind { HEADING, PARAGRAPH, LIST_ITEM, TASK, QUOTE, CALLOUT, CODE_BLOCK, TABLE, THEMATIC_BREAK, EMBED, UNSUPPORTED };
enum class ResolutionChoice { keep_current, apply_mine, edit };
struct PairingReceipt;
struct PairResponse;
struct Workspace;
struct Folder;
struct Attachment;
struct Version;
struct Animation;
struct Document;
struct Image;
struct Plain;
struct Unreadable;
struct Video;
struct Base;
struct Diagram;
struct Link;
struct Page;
struct PageReference;
struct ConversionJob;
struct ConversionGroupStatus;
struct Ambiguous;
struct Choice;
struct Proposed;
struct Splice;
struct PreviewHunk;
struct SourceBlock;
struct Merged;
struct Queued;
struct Recognised;
struct Rejected;
struct Superseded;
struct Unresolved;
struct ApplicationReceipt;
struct ProposalApplication;
struct NoteChanges;
struct SourceTransformation;
struct OffsetSplice;
struct MergeConflict;
struct DrawingScene;
struct PdfPage;
struct LibraryFile;
struct VaultIndex;
struct VaultChange;
struct Dataview;
struct ViewRow;
struct BoolValue;
struct DateValue;
struct LinkValue;
struct ListValue;
struct NullValue;
struct NumberValue;
struct TextValue;
struct ViewEntry;
struct ConversionRequest;
struct ExplicitCommand;
struct TargetCandidate;
struct ContentRect;
struct FrontmatterTarget;
struct DeleteRange;
struct MoveRange;
struct ToggleTask;
struct InkGroup;
struct Stroke;
struct PenSample;
struct CaptureFrame;
struct PngImage;
struct ApplyRequest;
struct ConflictResolution;
struct DrawingSave;
struct LibrarySave;
struct CreatePairingRequest;
struct PairingDevice;
struct RedeemPairingCode;
// Selected by the "kind" field.
using Node = std::variant<Attachment, Base, Diagram, Folder, Page>;
// Selected by the "kind" field.
using AttachmentMetadata = std::variant<Animation, Document, Image, Plain, Unreadable, Video>;
// Selected by the "kind" field.
using GroupOutcome = std::variant<Ambiguous, Merged, Proposed, Queued, Recognised, Rejected, Superseded, Unresolved>;
// Selected by the "kind" field.
using ReviewableEdit = std::variant<Ambiguous, Proposed>;
// Selected by the "kind" field.
using PropertyValue = std::variant<BoolValue, DateValue, LinkValue, ListValue, NullValue, NumberValue, TextValue>;
// Selected by the "kind" field.
using Action = std::variant<ExplicitCommand, InkGroup>;
// Selected by the "kind" field.
using EditCommand = std::variant<DeleteRange, MoveRange, ToggleTask>;

struct PairingReceipt {
    QString request_id{};
    qint64 expires_at{};
};

struct PairResponse {
    QString instance_id{};
    QString device_id{};
    QString token{};
};

struct Version {
    QString id{};
    QString hash{};
    qint64 size{};
    qint64 modified{};
};

struct PageReference {
    QString path{};
    QString name{};
    Version version{};
};

struct Folder {
    QString path{};
    QString name{};
    std::optional<QString> parent{};
    std::vector<Node> children{};
    std::optional<PageReference> folderNote{};
    FileFormat format{};
};

struct Workspace {
    QString name{};
    Folder root{};
};

struct Animation {
    int width{};
    int height{};
    int frames{};
};

struct Document {
    int pages{};
};

struct Image {
    int width{};
    int height{};
};

struct Plain {
};

struct Unreadable {
};

struct Video {
    int width{};
    int height{};
    std::optional<int> frames{};
};

struct Attachment {
    QString path{};
    QString name{};
    std::optional<QString> parent{};
    FileFormat format{};
    Version version{};
    AttachmentMetadata metadata{};
};

struct Base {
    QString path{};
    QString name{};
    std::optional<QString> parent{};
    Version version{};
    FileFormat format{};
};

struct Diagram {
    QString path{};
    QString name{};
    std::optional<QString> parent{};
    Version version{};
    std::vector<Link> links{};
    FileFormat format{};
};

struct Link {
    QString source{};
    std::optional<QString> target{};
    QString raw{};
    std::optional<QString> subpath{};
    std::optional<QString> alias{};
    LinkKind kind{};
    int start{};
    int end{};
};

struct Page {
    QString path{};
    QString name{};
    std::optional<QString> parent{};
    Version version{};
    QString title{};
    std::vector<Link> links{};
    FileFormat format{};
};

struct ConversionJob {
    QString jobId{};
    QString requestId{};
    std::vector<ConversionGroupStatus> groups{};
};

struct Ambiguous {
    QString editId{};
    std::vector<Choice> choices{};
};

struct Merged {
    QString groupId{};
};

struct Proposed {
    QString proposalId{};
    QString baseSourceHash{};
    std::vector<QString> strokeIds{};
    std::vector<Splice> splices{};
    QString resultHash{};
    std::vector<PreviewHunk> hunks{};
    int position{};
};

struct Queued {
};

struct Recognised {
    QString recognitionId{};
    std::vector<ReviewableEdit> edits{};
    std::vector<QString> unresolvedStrokeIds{};
};

struct Rejected {
    RejectionReason reason{};
};

struct Superseded {
};

struct Unresolved {
    std::vector<QString> strokeIds{};
};

struct ConversionGroupStatus {
    QString groupId{};
    qint64 revision{};
    GroupOutcome outcome{};
};

struct Choice {
    QString label{};
    Proposed proposal{};
};

struct Splice {
    int start{};
    int end{};
    QString text{};
};

struct PreviewHunk {
    int startLine{};
    std::vector<QString> before{};
    std::vector<QString> after{};
    std::vector<SourceBlock> blocks{};
};

struct SourceBlock {
    QString type{};
    int start{};
    int end{};
};

struct ApplicationReceipt {
    QString applicationId{};
    std::vector<ProposalApplication> proposals{};
    std::optional<QString> resultingSourceHash{};
};

struct ProposalApplication {
    QString proposalId{};
    ProposalState state{};
    std::vector<QString> retiredStrokeIds{};
    std::optional<QString> conflictId{};
};

struct NoteChanges {
    QString sourceHash{};
    std::vector<SourceTransformation> transformations{};
    std::vector<QString> unavailableHashes{};
    std::vector<QString> openConflictIds{};
};

struct SourceTransformation {
    QString fromSourceHash{};
    QString toSourceHash{};
    std::vector<OffsetSplice> splices{};
    std::vector<QString> appliedProposalIds{};
};

struct OffsetSplice {
    int start{};
    int end{};
    int length{};
};

struct MergeConflict {
    QString id{};
    QString notePath{};
    QString currentHash{};
    QString baseExcerpt{};
    QString currentExcerpt{};
    QString proposedExcerpt{};
};

struct DrawingScene {
    QString path{};
    QString hash{};
    QString scene{};
    std::map<QString, QString> images{};
    std::map<QString, QString> entries{};
    std::map<QString, PdfPage> pdfPages{};
};

struct PdfPage {
    QString path{};
    int page{};
    std::vector<int> rect{};
};

struct LibraryFile {
    QString path{};
    QString hash{};
    QString library{};
};

struct VaultIndex {
    std::vector<QString> folders{};
    std::map<QString, Version> files{};
    qint64 revision{};
};

struct VaultChange {
    qint64 revision{};
    std::map<QString, Version> upserted{};
    std::vector<QString> removed{};
    std::optional<std::vector<QString>> folders{};
    std::map<QString, QString> views{};
    std::vector<QString> removedViews{};
};

struct Dataview {
    QString id{};
    QString host{};
    QString raw{};
    std::optional<QString> base{};
    std::optional<QString> view{};
    std::vector<QString> columns{};
    std::vector<ViewRow> rows{};
    QString resultHash{};
    std::optional<QString> error{};
};

struct BoolValue {
    bool value{};
};

struct DateValue {
    QString value{};
};

struct LinkValue {
    QString raw{};
};

struct ListValue {
    std::vector<PropertyValue> items{};
};

struct NullValue {
};

struct NumberValue {
    double value{};
};

struct TextValue {
    QString value{};
};

struct ViewRow {
    QString path{};
    std::map<QString, PropertyValue> values{};
    std::optional<PropertyValue> group{};
};

struct ViewEntry {
    QString id{};
    QString host{};
    QString raw{};
    QString hash{};
};

struct ConversionRequest {
    QString requestId{};
    QString notePath{};
    QString baseSourceHash{};
    std::vector<Action> actions{};
};

struct DeleteRange {
    QString targetId{};
};

struct MoveRange {
    QString targetId{};
    QString destinationGapId{};
};

struct ToggleTask {
    QString targetId{};
};

struct ExplicitCommand {
    QString groupId{};
    qint64 revision{};
    std::vector<TargetCandidate> candidates{};
    EditCommand command{};
};

struct FrontmatterTarget {
    QString notePath{};
    QString baseSourceHash{};
    QString propertyKey{};
};

struct TargetCandidate {
    QString id{};
    QString blockId{};
    TargetKind kind{};
    int start{};
    int end{};
    QString markdown{};
    std::vector<ContentRect> bounds{};
    std::optional<FrontmatterTarget> frontmatterTarget{};
    std::optional<BlockKind> blockKind{};
};

struct ContentRect {
    double x{};
    double y{};
    double width{};
    double height{};
};

struct PngImage {
    QString pngBase64{};
};

struct CaptureFrame {
    ContentRect region{};
    double pixelsPerUnit{};
    PngImage inkCrop{};
    PngImage pageCrop{};
};

struct InkGroup {
    QString groupId{};
    qint64 revision{};
    std::vector<TargetCandidate> candidates{};
    std::vector<Stroke> strokes{};
    CaptureFrame capture{};
};

struct Stroke {
    QString id{};
    std::vector<PenSample> samples{};
};

struct PenSample {
    double x{};
    double y{};
    qint64 elapsedMs{};
    double pressure{};
};

struct ApplyRequest {
    QString requestId{};
    QString notePath{};
    std::vector<QString> proposalIds{};
};

struct ConflictResolution {
    QString requestId{};
    QString reviewedHash{};
    ResolutionChoice choice{};
    std::optional<QString> editedReplacement{};
};

struct DrawingSave {
    QString requestId{};
    std::optional<QString> baseHash{};
    QString scene{};
    std::map<QString, QString> images{};
    std::map<QString, QString> entries{};
};

struct LibrarySave {
    std::optional<QString> baseHash{};
    QString library{};
};

struct PairingDevice {
    QString name{};
    QString info{};
};

struct CreatePairingRequest {
    PairingDevice device{};
};

struct RedeemPairingCode {
    QString code{};
    PairingDevice device{};
    std::optional<QString> request_id{};
};

QByteArray encode(const ConversionRequest &request);
QByteArray encode(const ApplyRequest &request);
QByteArray encode(const ConflictResolution &request);
QByteArray encode(const DrawingSave &request);
QByteArray encode(const LibrarySave &request);
QByteArray encode(const CreatePairingRequest &request);
QByteArray encode(const RedeemPairingCode &request);
// Returns nullopt on invalid JSON and sets error to "<path>: <reason>".
template <typename T> std::optional<T> parse(const QByteArray &json, QString *error = nullptr);
extern template std::optional<PairingReceipt> parse<PairingReceipt>(const QByteArray &, QString *);
extern template std::optional<PairResponse> parse<PairResponse>(const QByteArray &, QString *);
extern template std::optional<Workspace> parse<Workspace>(const QByteArray &, QString *);
extern template std::optional<ConversionJob> parse<ConversionJob>(const QByteArray &, QString *);
extern template std::optional<ApplicationReceipt> parse<ApplicationReceipt>(const QByteArray &, QString *);
extern template std::optional<NoteChanges> parse<NoteChanges>(const QByteArray &, QString *);
extern template std::optional<MergeConflict> parse<MergeConflict>(const QByteArray &, QString *);
extern template std::optional<DrawingScene> parse<DrawingScene>(const QByteArray &, QString *);
extern template std::optional<LibraryFile> parse<LibraryFile>(const QByteArray &, QString *);
extern template std::optional<VaultIndex> parse<VaultIndex>(const QByteArray &, QString *);
extern template std::optional<VaultChange> parse<VaultChange>(const QByteArray &, QString *);
extern template std::optional<Dataview> parse<Dataview>(const QByteArray &, QString *);
extern template std::optional<std::vector<ViewEntry>> parse<std::vector<ViewEntry>>(const QByteArray &, QString *);
extern template std::optional<ConversionRequest> parse<ConversionRequest>(const QByteArray &, QString *);
extern template std::optional<ApplyRequest> parse<ApplyRequest>(const QByteArray &, QString *);
extern template std::optional<ConflictResolution> parse<ConflictResolution>(const QByteArray &, QString *);
extern template std::optional<DrawingSave> parse<DrawingSave>(const QByteArray &, QString *);
extern template std::optional<LibrarySave> parse<LibrarySave>(const QByteArray &, QString *);
extern template std::optional<CreatePairingRequest> parse<CreatePairingRequest>(const QByteArray &, QString *);
extern template std::optional<RedeemPairingCode> parse<RedeemPairingCode>(const QByteArray &, QString *);
}
