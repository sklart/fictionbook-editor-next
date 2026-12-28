#include "PrintPdfWriter.h"
#include "PrintPreview.h"
#include "../common/ExportFileTransaction.h"

#include <cairo-dwrite.h>
#include <cairo-pdf.h>

#include <charconv>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <unordered_map>
#include <unordered_set>

namespace FbePrint {
namespace {

using Face = std::unique_ptr<cairo_font_face_t, decltype(&cairo_font_face_destroy)>;
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;

bool CanSubset(IDWriteFontFace& face)
{
    if (face.GetSimulations() != DWRITE_FONT_SIMULATIONS_NONE)
        return false;
    const void* os2 = nullptr;
    UINT32 bytes = 0;
    void* table = nullptr;
    BOOL exists = FALSE;
    if (FAILED(face.TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('O', 'S', '/', '2'),
        &os2, &bytes, &table, &exists)) || !exists)
        return false;
    const auto* flags = static_cast<const unsigned char*>(os2);
    // Installable, preview/print and editable permissions permit this subset.
    // Restricted, no-subsetting, bitmap-only and unrecognized flags fail closed.
    const bool allowed = flags && bytes >= 10 && flags[8] == 0 &&
        (flags[9] == 0 || flags[9] == 4 || flags[9] == 8);
    face.ReleaseFontTable(table);
    return allowed;
}

std::wstring FontFamilyName(IDWriteFontCollection* collection, IDWriteFontFace& face)
{
    ATL::CComPtr<IDWriteFont> font;
    ATL::CComPtr<IDWriteFontFamily> family;
    ATL::CComPtr<IDWriteLocalizedStrings> names;
    if (!collection || FAILED(collection->GetFontFromFontFace(&face, &font)) ||
        FAILED(font->GetFontFamily(&family)) || FAILED(family->GetFamilyNames(&names)) ||
        !names->GetCount())
        return {};
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (FAILED(names->FindLocaleName(L"en-us", &index, &exists)) || !exists)
        index = 0;
    UINT32 length = 0;
    if (FAILED(names->GetStringLength(index, &length)) || !length || length > 256)
        return {};
    std::wstring name(length + 1, L'\0');
    if (FAILED(names->GetString(index, name.data(), length + 1)))
        return {};
    name.resize(length);
    return name;
}

HRESULT SetFace(cairo_t* context, IDWriteFontFace* font, std::unordered_map<IDWriteFontFace*, Face>& fonts)
{
    if (!font)
        return E_INVALIDARG;
    auto it = fonts.find(font);
    if (it == fonts.end()) {
        if (!CanSubset(*font))
            return PrintFontCannotEmbed;
        Face face(cairo_dwrite_font_face_create_for_dwrite_fontface(font), cairo_font_face_destroy);
        if (cairo_font_face_status(face.get()) != CAIRO_STATUS_SUCCESS)
            return E_FAIL;
        it = fonts.emplace(font, std::move(face)).first;
    }
    cairo_set_font_face(context, it->second.get());
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

HRESULT DrawRun(cairo_t* context, const PrintGlyphRun& run, double x, double y,
    std::unordered_map<IDWriteFontFace*, Face>& fonts)
{
    const auto face = SetFace(context, run.font, fonts);
    if (FAILED(face))
        return face;
    std::vector<cairo_glyph_t> glyphs;
    glyphs.reserve(run.glyphs.size());
    for (const auto& glyph : run.glyphs)
        glyphs.push_back({glyph.index, x + glyph.x, y + glyph.y});
    std::vector<cairo_text_cluster_t> clusters;
    clusters.reserve(run.clusters.size());
    for (const auto& cluster : run.clusters)
        clusters.push_back({cluster.utf8Bytes, cluster.glyphCount});
    cairo_set_font_size(context, run.points);
    const auto direction = run.reverseClusters ? CAIRO_TEXT_CLUSTER_FLAG_BACKWARD :
        static_cast<cairo_text_cluster_flags_t>(0);
    cairo_show_text_glyphs(context, run.utf8.data(), static_cast<int>(run.utf8.size()),
        glyphs.data(), static_cast<int>(glyphs.size()), clusters.data(), static_cast<int>(clusters.size()), direction);
    if (run.strike) {
        const auto& strike = *run.strike;
        cairo_rectangle(context, x + strike.left, y + strike.top, strike.width, strike.thickness);
        cairo_fill(context);
    }
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

void AppendCoordinate(std::string& attributes, double point)
{
    char buffer[48];
    const auto number = std::to_chars(buffer, buffer + sizeof(buffer), point, std::chars_format::fixed, 3);
    attributes.append(buffer, number.ptr);
}

std::string DestinationAction(const PrintDestination& location)
{
    auto action = "page=" + std::to_string(location.page) + " pos=[";
    AppendCoordinate(action, location.x);
    action += ' ';
    AppendCoordinate(action, location.y);
    action += ']';
    return action;
}

HRESULT DrawLinks(cairo_t* context, const PrintLinkLines& lines, std::size_t line, double x, double y,
    const MeasuredLine& box, const std::vector<PrintLinkTarget>& targets, bool annotate, bool underline = true)
{
    if (lines.empty())
        return S_OK;
    if (line >= lines.size())
        return E_INVALIDARG;
    for (const auto& region : lines[line]) {
        if (region.target >= targets.size())
            return E_INVALIDARG;
        const auto& target = targets[region.target];
        if (!target.destination && target.uri.empty())
            continue;
        if (annotate) {
            auto action = target.destination ? DestinationAction(*target.destination) : "uri='" + target.uri + "'";
            action += " rect=[";
            AppendCoordinate(action, x + region.left);
            action += ' ';
            AppendCoordinate(action, y);
            action += ' ';
            AppendCoordinate(action, region.width);
            action += ' ';
            AppendCoordinate(action, box.height);
            action += ']';
            cairo_tag_begin(context, CAIRO_TAG_LINK, action.c_str());
        }
        if (underline) {
            cairo_set_line_width(context, 0.4);
            cairo_move_to(context, x + region.left, y + box.baseline + 1);
            cairo_rel_line_to(context, region.width, 0);
            cairo_stroke(context);
        }
        if (annotate)
            cairo_tag_end(context, CAIRO_TAG_LINK);
    }
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

HRESULT DrawTocLine(cairo_t* context, const PrintTocRow& row, double left, double width, double baseline,
    std::unordered_map<IDWriteFontFace*, Face>& fonts)
{
    if (row.leaderEnd - row.leaderStart > 2.5) {
        cairo_save(context);
        constexpr double dots[]{0.4, 2.1};
        cairo_set_line_width(context, 0.65);
        cairo_set_line_cap(context, CAIRO_LINE_CAP_ROUND);
        cairo_set_dash(context, dots, 2, 0);
        cairo_move_to(context, left + row.leaderStart, baseline - 0.4);
        cairo_line_to(context, left + row.leaderEnd, baseline - 0.4);
        cairo_stroke(context);
        cairo_restore(context);
    }
    for (const auto& run : row.number) {
        const auto hr = DrawRun(context, run, left + width - row.columnWidth, baseline, fonts);
        if (FAILED(hr))
            return hr;
    }
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

HRESULT DrawInlineImages(cairo_t* context, const PrintInlineImageLines& images, std::size_t line,
    double left, double baseline, std::unordered_map<const PrintImage*, Surface>& surfaces);

HRESULT DrawTableRows(cairo_t* context, const PrintContentBlock& block, const BlockFragment& fragment,
    double left, const std::vector<PrintLinkTarget>& targets,
    std::unordered_map<IDWriteFontFace*, Face>& fonts,
    std::unordered_map<const PrintImage*, Surface>& surfaces, bool annotate)
{
    if (block.tableRows.size() != block.box.lines.size() || fragment.firstLine > block.tableRows.size() ||
        fragment.lineCount > block.tableRows.size() - fragment.firstLine)
        return E_INVALIDARG;
    double top = fragment.top;
    for (std::size_t row = fragment.firstLine; row < fragment.firstLine + fragment.lineCount; ++row) {
        for (const auto& cell : block.tableRows[row]) {
            if (cell.lines.size() != cell.glyphs.size())
                return E_INVALIDARG;
            const double x = left + cell.left;
            const double y = top + cell.top;
            cairo_rectangle(context, x, y, cell.width, cell.height);
            if (cell.header) {
                cairo_set_source_rgb(context, 0.94, 0.94, 0.94);
                cairo_fill_preserve(context);
            }
            cairo_set_source_rgb(context, 0, 0, 0);
            cairo_set_line_width(context, 0.45);
            cairo_stroke(context);
            double lineTop = y + cell.textTop;
            for (std::size_t line = 0; line < cell.lines.size(); ++line) {
                const auto baseline = lineTop + cell.lines[line].baseline;
                const auto images = DrawInlineImages(context, cell.inlineImages, line, x + TableCellPadding,
                    baseline, surfaces);
                if (FAILED(images))
                    return images;
                for (const auto& run : cell.glyphs[line]) {
                    const auto hr = DrawRun(context, run, x + TableCellPadding, baseline, fonts);
                    if (FAILED(hr))
                        return hr;
                }
                const auto link = DrawLinks(context, cell.links, line, x + TableCellPadding, lineTop,
                    cell.lines[line], targets, annotate);
                if (FAILED(link))
                    return link;
                lineTop += cell.lines[line].height;
            }
        }
        top += block.box.lines[row];
    }
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

HRESULT DrawPlacedImage(cairo_t* context, const PrintImage& image, double left, double top,
    std::unordered_map<const PrintImage*, Surface>& surfaces)
{
    auto it = surfaces.find(&image);
    if (it == surfaces.end()) {
        // The source is painted read-only. The plan retains the buffer and
        // any JPEG bytes through the destruction of the PDF surface.
        Surface surface(cairo_image_surface_create_for_data(const_cast<unsigned char*>(image.pixels.data()),
            CAIRO_FORMAT_ARGB32, static_cast<int>(image.pixelWidth), static_cast<int>(image.pixelHeight),
            static_cast<int>(image.pixelWidth * 4U)), cairo_surface_destroy);
        if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS)
            return E_FAIL;
        if (!image.originalJpeg.empty() && cairo_surface_set_mime_data(surface.get(), CAIRO_MIME_TYPE_JPEG,
            image.originalJpeg.data(), static_cast<unsigned long>(image.originalJpeg.size()), nullptr, nullptr) !=
            CAIRO_STATUS_SUCCESS)
            return E_FAIL;
        it = surfaces.emplace(&image, std::move(surface)).first;
    }

    cairo_save(context);
    cairo_translate(context, left, top);
    cairo_scale(context, image.width / image.pixelWidth, image.height / image.pixelHeight);
    cairo_set_source_surface(context, it->second.get(), 0, 0);
    cairo_rectangle(context, 0, 0, image.pixelWidth, image.pixelHeight);
    cairo_fill(context);
    cairo_restore(context);
    cairo_set_source_rgb(context, 0, 0, 0);
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

HRESULT DrawInlineImages(cairo_t* context, const PrintInlineImageLines& images, std::size_t line,
    double left, double baseline, std::unordered_map<const PrintImage*, Surface>& surfaces)
{
    if (images.empty())
        return S_OK;
    if (line >= images.size())
        return E_INVALIDARG;
    for (const auto& item : images[line]) {
        const auto hr = DrawPlacedImage(context, *item.image, left + item.left, baseline - item.image->height, surfaces);
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

HRESULT DrawImage(cairo_t* context, const PrintContentBlock& block, double left, double top,
    double width, std::unordered_map<const PrintImage*, Surface>& surfaces,
    std::unordered_map<IDWriteFontFace*, Face>& fonts)
{
    const auto& placement = *block.illustration;
    const auto& image = *placement.image;
    const auto status = DrawPlacedImage(context, image, left + (width - image.width) / 2, top + placement.top, surfaces);
    if (FAILED(status))
        return status;
    double y = top + placement.top + image.height + placement.captionGap;
    for (std::size_t line = 0; line < block.lines.size(); ++line) {
        for (const auto& run : block.glyphs[line]) {
            const auto hr = DrawRun(context, run, left, y + block.lines[line].baseline, fonts);
            if (FAILED(hr))
                return hr;
        }
        y += block.lines[line].height;
    }
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

std::string Utf8(std::wstring_view text)
{
    if (text.empty() || text.size() > INT_MAX)
        return {};
    const auto count = static_cast<int>(text.size());
    const int bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), count,
        nullptr, 0, nullptr, nullptr);
    if (!bytes)
        return {};
    std::string result(static_cast<std::size_t>(bytes), '\0');
    return ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), count,
        result.data(), bytes, nullptr, nullptr) == bytes ? result : std::string{};
}

void ClearPdfIoError()
{
    _set_doserrno(0);
    errno = 0;
}

HRESULT PdfIoError(int error)
{
    unsigned long system = 0;
    _get_doserrno(&system);
    if (system)
        return HRESULT_FROM_WIN32(system);
    return error == ENOSPC ? HRESULT_FROM_WIN32(ERROR_DISK_FULL) : STG_E_WRITEFAULT;
}

struct PdfStream {
    FILE* file;
    HRESULT error = S_OK;
};

cairo_status_t WriteBytes(void* closure, const unsigned char* bytes, unsigned int size)
{
    auto& output = *static_cast<PdfStream*>(closure);
    if (SUCCEEDED(output.error)) {
        ClearPdfIoError();
        if (::fwrite(bytes, 1, size, output.file) == size)
            return CAIRO_STATUS_SUCCESS;
        output.error = PdfIoError(errno);
    }
    return CAIRO_STATUS_WRITE_ERROR;
}

using Outline = std::vector<std::pair<std::size_t, int>>;

HRESULT PaintPage(cairo_t* context, const PrintBookPlan& plan, std::size_t index,
    std::unordered_map<IDWriteFontFace*, Face>& fonts, std::unordered_map<const PrintImage*, Surface>& images,
    Outline* outline, const std::function<bool()>& cancelled)
{
    const auto& page = plan.pages[index];
    const bool pdf = cairo_surface_get_type(cairo_get_target(context)) == CAIRO_SURFACE_TYPE_PDF;
    if (page.footnoteRule) {
        cairo_set_source_rgb(context, 0, 0, 0);
        cairo_set_line_width(context, 0.45);
        cairo_move_to(context, page.geometry.left, *page.footnoteRule);
        cairo_rel_line_to(context, page.geometry.ContentWidth() * 0.28, 0);
        cairo_stroke(context);
    }
    for (const auto& fragment : page.fragments) {
        if (cancelled && cancelled())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        if (fragment.block >= plan.blocks.size())
            return E_INVALIDARG;
        const auto& block = plan.blocks[fragment.block];
        if (block.illustration) {
            if (!block.illustration->image || fragment.firstLine != 0 || fragment.lineCount != 1 ||
                block.lines.size() != block.glyphs.size())
                return E_INVALIDARG;
            const auto hr = DrawImage(context, block, page.geometry.left, fragment.top,
                page.geometry.ContentWidth(), images, fonts);
            if (FAILED(hr))
                return hr;
            continue;
        }
        if (!block.tableRows.empty()) {
            const auto hr = DrawTableRows(context, block, fragment, page.geometry.left,
                plan.linkTargets, fonts, images, pdf);
            if (FAILED(hr))
                return hr;
            continue;
        }
        if (block.lines.empty())
            continue;
        if (outline && !fragment.firstLine && block.headingLevel && !block.heading.empty()) {
            while (!outline->empty() && outline->back().first >= block.headingLevel)
                outline->pop_back();
            const int parent = outline->empty() ? CAIRO_PDF_OUTLINE_ROOT : outline->back().second;
            const auto label = Utf8(block.heading);
            const auto target = DestinationAction({index + 1, page.geometry.left, fragment.top});
            const auto entry = cairo_pdf_surface_add_outline(cairo_get_target(context), parent, label.c_str(), target.c_str(), {});
            if (!entry || label.empty())
                return E_FAIL;
            outline->emplace_back(block.headingLevel, entry);
        }
        if (fragment.firstLine > block.lines.size() || fragment.lineCount > block.lines.size() - fragment.firstLine ||
            block.lines.size() != block.glyphs.size())
            return E_INVALIDARG;
        double y = fragment.top + block.textTop;
        for (std::size_t i = 0; i < fragment.lineCount; ++i) {
            const auto line = fragment.firstLine + i;
            const auto left = page.geometry.left + block.TextLeft(line);
            const auto baseline = y + block.lines[line].baseline;
            const auto placed = DrawInlineImages(context, block.inlineImages, line, left, baseline, images);
            if (FAILED(placed))
                return placed;
            for (const auto& run : block.glyphs[line]) {
                const auto hr = DrawRun(context, run, left, baseline, fonts);
                if (FAILED(hr))
                    return hr;
            }
            const auto linkLeft = block.toc ? page.geometry.left : left;
            const auto link = DrawLinks(context, block.links, line, linkLeft, y,
                block.lines[line], plan.linkTargets, pdf, !block.toc);
            if (FAILED(link))
                return link;
            if (block.toc && line + 1 == block.lines.size()) {
                const auto hr = DrawTocLine(context, *block.toc, page.geometry.left,
                    page.geometry.ContentWidth(), y + block.lines[line].baseline, fonts);
                if (FAILED(hr))
                    return hr;
            }
            y += block.lines[line].height;
        }
    }
    if (cancelled && cancelled())
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    for (const auto* labels : {&plan.runningHeaders, &plan.folios}) {
        if (labels->empty() || !(*labels)[index])
            continue;
        const auto& label = *(*labels)[index];
        for (const auto& run : label.glyphs) {
            const auto hr = DrawRun(context, run, page.geometry.left, label.top + label.line.baseline, fonts);
            if (FAILED(hr))
                return hr;
        }
    }
    return cairo_status(context) == CAIRO_STATUS_SUCCESS ? S_OK : E_FAIL;
}

HRESULT Render(PdfStream& output, const PrintBookPlan& plan, const std::function<bool()>& cancelled)
{
    if ((!plan.folios.empty() && plan.folios.size() != plan.pages.size()) ||
        (!plan.runningHeaders.empty() && plan.runningHeaders.size() != plan.pages.size()))
        return E_INVALIDARG;
    const auto paper = plan.pages.front().geometry.paper;
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create_for_stream(WriteBytes, &output, paper.width, paper.height),
        cairo_surface_destroy);
    if (cairo_surface_status(pdf.get()) != CAIRO_STATUS_SUCCESS)
        return E_FAIL;
    cairo_pdf_surface_restrict_to_version(pdf.get(), CAIRO_PDF_VERSION_1_7);
    const auto& metadata = plan.metadata;
    const std::pair<cairo_pdf_metadata_t, std::wstring_view> fields[]{
        {CAIRO_PDF_METADATA_TITLE, metadata.title}, {CAIRO_PDF_METADATA_AUTHOR, metadata.author},
        {CAIRO_PDF_METADATA_SUBJECT, metadata.subject}, {CAIRO_PDF_METADATA_KEYWORDS, metadata.keywords}};
    for (const auto& field : fields) {
        if (field.second.empty())
            continue;
        const auto value = Utf8(field.second);
        if (value.empty() || value.find('\0') != value.npos)
            return E_INVALIDARG;
        cairo_pdf_surface_set_metadata(pdf.get(), field.first, value.c_str());
    }
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()), cairo_destroy);
    std::unordered_map<IDWriteFontFace*, Face> fonts;
    std::unordered_map<const PrintImage*, Surface> images;
    Outline outline;

    for (std::size_t index = 0; index < plan.pages.size(); ++index) {
        const auto& page = plan.pages[index];
        cairo_pdf_surface_set_size(pdf.get(), page.geometry.paper.width, page.geometry.paper.height);
        const auto hr = PaintPage(context.get(), plan, index, fonts, images,
            plan.includeBookmarks ? &outline : nullptr, cancelled);
        if (FAILED(hr))
            return hr;
        cairo_show_page(context.get());
        if (cairo_status(context.get()) != CAIRO_STATUS_SUCCESS)
            return E_FAIL;
    }
    cairo_surface_finish(pdf.get());
    return cairo_surface_status(pdf.get()) == CAIRO_STATUS_SUCCESS ? S_OK : STG_E_WRITEFAULT;
}

}

HRESULT CheckPrintFontEmbedding(IDWriteFactory& factory, PrintBookPlan& plan,
    const std::function<bool()>& cancelled)
{
    plan.problemFontNames.clear();
    std::vector<IDWriteFontFace*> rejected;
    std::unordered_set<IDWriteFontFace*> checked;
    const auto checkRuns = [&](const std::vector<PrintGlyphRun>& runs) {
        for (const auto& run : runs) {
            if (run.font && checked.insert(run.font).second && !CanSubset(*run.font))
                rejected.push_back(run.font);
        }
    };
    for (const auto& page : plan.pages) {
        for (const auto& fragment : page.fragments) {
            if (cancelled && cancelled())
                return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            if (fragment.block >= plan.blocks.size())
                return E_INVALIDARG;
            const auto& block = plan.blocks[fragment.block];
            if (block.illustration) {
                for (const auto& line : block.glyphs)
                    checkRuns(line);
                continue;
            }
            const bool table = !block.tableRows.empty();
            const auto count = table ? block.tableRows.size() : block.glyphs.size();
            if (!table && !count)
                continue;
            if (fragment.firstLine > count || fragment.lineCount > count - fragment.firstLine)
                return E_INVALIDARG;
            const auto end = fragment.firstLine + fragment.lineCount;
            for (auto line = fragment.firstLine; line < end; ++line) {
                if (table) {
                    for (const auto& cell : block.tableRows[line])
                        for (const auto& glyphs : cell.glyphs)
                            checkRuns(glyphs);
                } else {
                    checkRuns(block.glyphs[line]);
                    if (block.toc && line + 1 == count)
                        checkRuns(block.toc->number);
                }
            }
        }
    }
    for (const auto* labels : {&plan.runningHeaders, &plan.folios})
        for (const auto& label : *labels)
            if (label)
                checkRuns(label->glyphs);
    if (rejected.empty())
        return S_OK;

    ATL::CComPtr<IDWriteFontCollection> collection;
    factory.GetSystemFontCollection(&collection);
    std::unordered_set<std::wstring> listed;
    for (auto* face : rejected) {
        auto name = FontFamilyName(collection, *face);
        if (name.empty() || !listed.insert(name).second)
            continue;
        if (!plan.problemFontNames.empty())
            plan.problemFontNames += L", ";
        plan.problemFontNames += name;
    }
    return PrintFontCannotEmbed;
}

HRESULT WritePrintPdf(const PrintBookPlan& plan, const wchar_t* destination, bool overwrite,
    const std::function<bool()>& cancelled)
try {
    if (!destination || !*destination || plan.pages.empty())
        return E_INVALIDARG;
    FbeExport::FileTransaction transaction;
    std::wstring staged;
    HRESULT hr = transaction.Stage(destination, staged);
    if (FAILED(hr))
        return hr;
    FILE* file = nullptr;
    ClearPdfIoError();
    const auto opened = _wfopen_s(&file, staged.c_str(), L"wb");
    if (opened)
        return PdfIoError(opened);
    std::unique_ptr<FILE, decltype(&::fclose)> output(file, ::fclose);
    PdfStream stream{output.get()};
    hr = Render(stream, plan, cancelled);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return hr;
    if (FAILED(stream.error))
        return stream.error;
    if (FAILED(hr))
        return hr;
    ClearPdfIoError();
    if (::fclose(output.release()) != 0)
        return PdfIoError(errno);
    if (cancelled && cancelled())
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    return transaction.Commit(overwrite);
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

HRESULT RenderPrintPreview(const PrintBookPlan& plan, std::size_t pageIndex, double pixelsPerPoint,
    bool showMargins, PrintPreviewBitmap& result, const std::function<bool()>& cancelled, const RECT* region)
try {
    result = {};
    if (pageIndex >= plan.pages.size() || !std::isfinite(pixelsPerPoint) || pixelsPerPoint <= 0 ||
        (!plan.folios.empty() && plan.folios.size() != plan.pages.size()))
        return E_INVALIDARG;
    if (cancelled && cancelled())
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);

    const auto& page = plan.pages[pageIndex];
    const double pageWidth = std::ceil(page.geometry.paper.width * pixelsPerPoint);
    const double pageHeight = std::ceil(page.geometry.paper.height * pixelsPerPoint);
    if (!std::isfinite(pageWidth) || !std::isfinite(pageHeight) || pageWidth < 1 || pageHeight < 1)
        return E_INVALIDARG;
    if (region && (region->left < 0 || region->top < 0 || region->right > pageWidth ||
        region->bottom > pageHeight || region->left >= region->right || region->top >= region->bottom))
        return E_INVALIDARG;
    const double width = region ? region->right - region->left : pageWidth;
    const double height = region ? region->bottom - region->top : pageHeight;
    if (width > 8192 || height > 8192 || width * height > 16000000)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    PrintPreviewBitmap bitmap;
    bitmap.width = static_cast<unsigned>(width);
    bitmap.height = static_cast<unsigned>(height);
    bitmap.stride = bitmap.width * 4U;
    bitmap.pixels.resize(static_cast<std::size_t>(bitmap.stride) * bitmap.height);
    Surface surface(cairo_image_surface_create_for_data(bitmap.pixels.data(), CAIRO_FORMAT_ARGB32,
        static_cast<int>(bitmap.width), static_cast<int>(bitmap.height), static_cast<int>(bitmap.stride)),
        cairo_surface_destroy);
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS)
        return E_FAIL;
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()), cairo_destroy);
    cairo_set_source_rgb(context.get(), 1, 1, 1);
    cairo_paint(context.get());
    cairo_set_source_rgb(context.get(), 0, 0, 0);
    if (region)
        cairo_translate(context.get(), -region->left, -region->top);
    cairo_scale(context.get(), pixelsPerPoint, pixelsPerPoint);
    std::unordered_map<IDWriteFontFace*, Face> fonts;
    std::unordered_map<const PrintImage*, Surface> images;
    const auto hr = PaintPage(context.get(), plan, pageIndex, fonts, images, nullptr, cancelled);
    if (FAILED(hr))
        return hr;
    if (showMargins) {
        const auto& box = page.geometry;
        const double pixel = 1 / pixelsPerPoint;
        const double dashes[]{4 * pixel, 3 * pixel};
        cairo_set_source_rgb(context.get(), 0.32, 0.48, 0.67);
        cairo_set_line_width(context.get(), pixel);
        cairo_set_dash(context.get(), dashes, 2, 0);
        cairo_rectangle(context.get(), box.left, box.top, box.ContentWidth(), box.ContentHeight());
        cairo_stroke(context.get());
    }
    if (cairo_status(context.get()) != CAIRO_STATUS_SUCCESS)
        return E_FAIL;
    cairo_surface_flush(surface.get());
    result = std::move(bitmap);
    return S_OK;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

}
