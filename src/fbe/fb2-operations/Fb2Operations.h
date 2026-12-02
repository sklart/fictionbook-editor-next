#pragma once

#include <cstdint>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "../archive/ArchiveReader.h"

// Include after stdafx.h, which provides the editor's MSXML6 type library.
namespace Fb2Operations {

struct Source {
    std::wstring path;
    std::wstring xml; // Nonempty for a detached snapshot of the open book.
    std::optional<FbeArchive::Entry> archiveEntry{};
    bool unsavedSnapshot = false;
    std::wstring snapshotArchiveMember{};
};

inline constexpr size_t NoSection = static_cast<size_t>(-1);

struct Error {
    std::wstring message;
    std::wstring unsupportedNote{};
    size_t source = NoSection;
};

struct SectionInfo {
    size_t parent = NoSection;
    size_t depth = 1;
    std::wstring title, id;
    std::vector<std::wstring> notes, images, warnings;
    std::vector<size_t> linkedSections;
};

enum class InternalLinkKind { Text, Image, Note, Other };
enum class MergeLinkProblem { InvalidSource, ExcludedTarget };

struct MergeLinkIssue {
    size_t index{};
    size_t origin = NoSection;
    std::wstring target, section, excerpt, message, originalXml;
    InternalLinkKind kind{};
    MergeLinkProblem problem{};
    bool canUnlink{};
};

struct MergeSectionLink {
    size_t index{}, origin{}, target{};
};

struct MergeLinkRepair {
    size_t index{};
    std::wstring originalXml;
    // No target means the user confirmed unwrapping an ordinary text link.
    std::optional<std::wstring> target;
};

struct BookInfo {
    std::wstring title, author, language, series, seriesNumber, error;
    std::vector<std::wstring> sections, warnings;
    std::vector<SectionInfo> outline;
    std::vector<MergeLinkIssue> linkIssues;
    std::vector<MergeSectionLink> mergeSectionLinks;
    std::wstring metadataXml;
    size_t sectionCount{}, noteCount{}, imageCount{};
    uint64_t size{};
    bool hasCover{};
};

struct MergeBookSelection {
    size_t source;
    std::wstring wrapperTitle;
    std::vector<size_t> sections;
    std::vector<std::pair<size_t, std::vector<std::wstring>>> groups;
    std::vector<MergeLinkRepair> linkRepairs{};
};

enum class MergeLayout { BookSections, DirectSections, CustomGroups };

enum class AnnotationMode { Primary, Combined, Contents, Empty };
enum class SourceMetadataMode { None, Brief, Detailed };
enum class MetadataField : size_t {
    Title, Authors, Genres, Language, Keywords, Series, Annotation, Cover, Publication,
    DocumentAuthors, SourceUrls, SourceOcr, ProgramUsed, Count
};
inline constexpr size_t MetadataFieldCount = static_cast<size_t>(MetadataField::Count);
using MetadataValues = std::array<std::wstring, MetadataFieldCount>;

struct MergeMetadataOptions {
    AnnotationMode annotation = AnnotationMode::Primary;
    std::array<std::optional<std::wstring>, MetadataFieldCount> edits;
    SourceMetadataMode sourceBooks = SourceMetadataMode::None;
};

struct SourceMetadataSummary {
    size_t books{}, authors{}, translators{};
    std::vector<std::wstring> warnings;
    SourceMetadataMode mode = SourceMetadataMode::None;
};

enum class CoverMode { Primary, OtherBook, None, External };
enum class OtherCoverMode { Insert, KeepBinary, DropUnused };

struct CoverImage {
    std::wstring path, mime;
    std::vector<uint8_t> bytes;
};

struct MergeCoverOptions {
    CoverMode mode = CoverMode::Primary;
    OtherCoverMode otherCovers = OtherCoverMode::Insert;
    size_t source = NoSection;
    std::shared_ptr<const CoverImage> external;
};

enum class StylesheetPolicy { StopOnConflict, Primary, OtherBook, Compatible };

struct MergeStylesheetOptions {
    StylesheetPolicy policy = StylesheetPolicy::StopOnConflict;
    size_t source = NoSection;
};

struct MergePlan {
    std::vector<MergeBookSelection> books;
    MergeLayout layout = MergeLayout::BookSections;
    MergeMetadataOptions metadata;
    MergeCoverOptions cover;
    MergeStylesheetOptions styles;
    bool deduplicateBinaries = false;
    bool renumberNotes = false;
};

enum class SplitContext { Parents, Shells, NamesOnly, Standalone };
enum class SplitCoverMode { EveryPart, FirstPart };

struct SplitLinkRemoval {
    size_t linkIndex{};
    std::wstring anchorXml;
};

struct SplitSelection {
    std::vector<size_t> sections;
    SplitContext context = SplitContext::Parents;
    std::wstring title;
    std::vector<SplitLinkRemoval> unlink{};
    bool keepCover = true;
};

struct SizedSplitPart {
    SplitSelection selection;
    uint64_t estimatedBytes{};
    bool exceedsTarget{};
};

enum class SplitLinkAction { Combine, Exclude, Unlink };

struct SplitLinkAdjustment {
    std::vector<SplitSelection> parts;
    std::vector<std::wstring> removals;
    std::vector<std::wstring> excluded{};
};

struct SplitLinkInspection {
    size_t conflicts{};
    std::vector<std::wstring> affected;
};

struct BinaryDeduplication {
    bool requested = false;
    size_t removed{};
    uint64_t base64Bytes{};
    std::vector<std::pair<std::wstring, std::wstring>> aliases;
};

struct NoteNumbering {
    size_t original{}, numbered{}, references{}, repeated{}, unreferenced{};
};

struct Result {
    MSXML2::IXMLDOMDocument2Ptr document;
    size_t sectionCount{}, noteCount{}, imageCount{}, renamedIds{}, auxiliaryBodyCount{};
    std::vector<std::pair<std::wstring, std::wstring>> idChanges;
    std::vector<std::wstring> warnings;
    std::wstring externalCoverPath;
    BinaryDeduplication deduplication;
    std::optional<NoteNumbering> noteNumbering;
    std::optional<SourceMetadataSummary> sourceMetadata;
};

using Cancel = std::function<bool()>;
enum class OperationPhase { Scan, Analyze, CheckTargets, Structure, Sections, Notes, Images, Validate, Write, Publish };
using OperationProgress = std::function<void(OperationPhase)>;

// Construct, use and destroy on the same COM apartment.
class SplitOperation {
    struct State;
    std::unique_ptr<State> state;

public:
    SplitOperation(const Source& source, std::vector<SplitSelection> selections, const Cancel& cancel = {});
    ~SplitOperation();
    SplitOperation(const SplitOperation&) = delete;
    SplitOperation& operator=(const SplitOperation&) = delete;

    Result BuildPart(size_t index, const Cancel& cancel = {}, const OperationProgress& progress = {}) const;
};

MSXML2::IXMLDOMDocument2Ptr Load(const Source& source, const Cancel& cancel = {});
bool IsFb2Zip(const std::wstring& path);
std::vector<Source> ListZipSources(const std::wstring& path, const Cancel& cancel = {});
CComPtr<IStream> CancellableStream(IStream* stream, const Cancel& cancel);
BookInfo Analyze(const Source& source, const Cancel& cancel = {});
std::vector<MergeLinkIssue> CheckMergeLinks(const Source& source, const MergeBookSelection& selection,
    const Cancel& cancel = {});
MetadataValues PreviewMergeMetadata(const std::vector<const BookInfo*>& books, size_t primary, AnnotationMode mode);
SourceMetadataSummary PreviewSourceMetadata(const std::vector<const BookInfo*>& books, SourceMetadataMode mode);
void CheckMetadataEdit(MetadataField field, const std::wstring& value);
void ReplaceBookMetadataField(const MSXML2::IXMLDOMDocument2Ptr& document, const wchar_t* section,
    const wchar_t* field, const std::vector<MSXML2::IXMLDOMNodePtr>& values);
NoteNumbering RenumberBookNotes(const MSXML2::IXMLDOMDocument2Ptr& document, const std::wstring& bodyName,
    const Cancel& cancel = {});
CoverImage LoadCoverImage(const std::wstring& path);
Result Merge(const std::vector<Source>& sources, size_t metadataSource, const Cancel& cancel = {},
    const std::wstring& titleOverride = {}, const MergePlan* plan = nullptr, const OperationProgress& progress = {});
Result Split(const Source& source, size_t sectionIndex, const Cancel& cancel = {});
Result Split(const Source& source, const SplitSelection& selection, const Cancel& cancel = {});
std::vector<SizedSplitPart> PlanSplitBySize(const Source& source, uint64_t targetBytes, const Cancel& cancel = {},
    SplitCoverMode cover = SplitCoverMode::EveryPart, const OperationProgress& progress = {});
SplitLinkAdjustment AdjustSplitLinks(const Source& source, std::vector<SplitSelection> parts,
    SplitLinkAction action, const Cancel& cancel = {}, const OperationProgress& progress = {},
    SplitLinkInspection* inspection = nullptr);
SplitLinkInspection InspectSplitLinks(const Source& source, const std::vector<SplitSelection>& parts,
    const Cancel& cancel = {});
std::wstring SplitTitle(const BookInfo& book, const SplitSelection& selection);
void Validate(const MSXML2::IXMLDOMDocument2Ptr& document,
    const std::wstring& schemaPath, const Cancel& cancel = {});
void ValidateSemantics(const MSXML2::IXMLDOMDocument2Ptr& document, const Cancel& cancel,
    std::vector<std::wstring>& warnings, const std::atomic_bool* cancelled = nullptr);
std::array<BYTE, 32> BinarySha256(const std::wstring& base64);

}
