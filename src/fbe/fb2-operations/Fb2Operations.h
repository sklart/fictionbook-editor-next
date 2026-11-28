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

// Include after stdafx.h, which provides the editor's MSXML6 type library.
namespace Fb2Operations {

struct Source {
    std::wstring path;
    std::wstring xml; // Nonempty for a detached snapshot of the open book.
};

struct Error {
    std::wstring message;
};

inline constexpr size_t NoSection = static_cast<size_t>(-1);

struct SectionInfo {
    size_t parent = NoSection;
    size_t depth = 1;
    std::wstring title, id;
    std::vector<std::wstring> notes, images, warnings;
    std::vector<size_t> linkedSections;
};

struct BookInfo {
    std::wstring title, author, language, series, seriesNumber, error;
    std::vector<std::wstring> sections, warnings;
    std::vector<SectionInfo> outline;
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
};

enum class MergeLayout { BookSections, DirectSections, CustomGroups };

enum class AnnotationMode { Primary, Combined, Contents, Empty };
enum class MetadataField : size_t { Title, Authors, Genres, Language, Keywords, Series, Annotation, Cover, Publication, Count };
inline constexpr size_t MetadataFieldCount = static_cast<size_t>(MetadataField::Count);
using MetadataValues = std::array<std::wstring, MetadataFieldCount>;

struct MergeMetadataOptions {
    AnnotationMode annotation = AnnotationMode::Primary;
    std::array<std::optional<std::wstring>, MetadataFieldCount> edits;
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
};

enum class SplitContext { Parents, Shells, NamesOnly, Standalone };

struct SplitSelection {
    std::vector<size_t> sections;
    SplitContext context = SplitContext::Parents;
    std::wstring title;
};

struct BinaryDeduplication {
    bool requested = false;
    size_t removed{};
    uint64_t base64Bytes{};
    std::vector<std::pair<std::wstring, std::wstring>> aliases;
};

struct Result {
    MSXML2::IXMLDOMDocument2Ptr document;
    size_t sectionCount{}, noteCount{}, imageCount{}, renamedIds{}, auxiliaryBodyCount{};
    std::vector<std::pair<std::wstring, std::wstring>> idChanges;
    std::vector<std::wstring> warnings;
    std::wstring externalCoverPath;
    BinaryDeduplication deduplication;
};

using Cancel = std::function<bool()>;

MSXML2::IXMLDOMDocument2Ptr Load(const Source& source);
BookInfo Analyze(const Source& source, const Cancel& cancel = {});
MetadataValues PreviewMergeMetadata(const std::vector<const BookInfo*>& books, size_t primary, AnnotationMode mode);
void CheckMetadataEdit(MetadataField field, const std::wstring& value);
CoverImage LoadCoverImage(const std::wstring& path);
Result Merge(const std::vector<Source>& sources, size_t metadataSource, const Cancel& cancel = {},
    const std::wstring& titleOverride = {}, const MergePlan* plan = nullptr);
Result Split(const Source& source, size_t sectionIndex, const Cancel& cancel = {});
Result Split(const Source& source, const SplitSelection& selection, const Cancel& cancel = {});
std::wstring SplitTitle(const BookInfo& book, const SplitSelection& selection);
void Validate(const MSXML2::IXMLDOMDocument2Ptr& document,
    const std::wstring& schemaPath, const Cancel& cancel = {});
void ValidateSemantics(const MSXML2::IXMLDOMDocument2Ptr& document, const Cancel& cancel,
    std::vector<std::wstring>& warnings, const std::atomic_bool* cancelled = nullptr);
std::array<BYTE, 32> BinarySha256(const std::wstring& base64);

}
