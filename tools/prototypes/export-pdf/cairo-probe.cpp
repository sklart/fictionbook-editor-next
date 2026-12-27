#include <atlbase.h>
#include <dwrite.h>
#include <cairo-dwrite.h>
#include <cairo-pdf.h>

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../../../src/export-pdf/PrintPageGeometry.h"

namespace {
using Face = std::unique_ptr<cairo_font_face_t, decltype(&cairo_font_face_destroy)>;

void Require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class FixtureFont
{
public:
    FixtureFont(IDWriteFactory& factory, const wchar_t* path)
        : cairoFace_(nullptr, cairo_font_face_destroy)
    {
        CComPtr<IDWriteFontFile> file;
        Require(SUCCEEDED(factory.CreateFontFileReference(path, nullptr, &file)), "font file");
        IDWriteFontFile* files[] = {file};
        Require(SUCCEEDED(factory.CreateFontFace(DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, files,
            0, DWRITE_FONT_SIMULATIONS_NONE, &face_)), "font face");
        const void* os2 = nullptr;
        UINT32 bytes = 0;
        void* table = nullptr;
        BOOL exists = FALSE;
        Require(SUCCEEDED(face_->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('O', 'S', '/', '2'),
            &os2, &bytes, &table, &exists)), "read embedding permissions");
        const auto* flags = static_cast<const unsigned char*>(os2);
        const bool allowed = exists && bytes >= 10 && flags[8] == 0 && flags[9] == 0;
        if (exists)
            face_->ReleaseFontTable(table);
        Require(allowed, "fixture font does not permit unrestricted embedding");
        cairoFace_.reset(cairo_dwrite_font_face_create_for_dwrite_fontface(face_));
        Require(cairo_font_face_status(cairoFace_.get()) == CAIRO_STATUS_SUCCESS, "Cairo font face");
        face_->GetMetrics(&metrics_);
    }

    void Show(cairo_t* context, std::u32string_view text, double x, double y, double size) const
    {
        std::string utf8;
        std::vector<cairo_glyph_t> glyphs;
        std::vector<cairo_text_cluster_t> clusters;
        for (const char32_t ch : text) {
            const auto code = static_cast<UINT32>(ch);
            UINT16 id = 0;
            Require(SUCCEEDED(face_->GetGlyphIndices(&code, 1, &id)) && id != 0, "missing fixture glyph");
            DWRITE_GLYPH_METRICS glyphMetrics{};
            Require(SUCCEEDED(face_->GetDesignGlyphMetrics(&id, 1, &glyphMetrics)), "glyph metrics");
            glyphs.push_back({id, x, y});
            x += glyphMetrics.advanceWidth * size / metrics_.designUnitsPerEm;

            const unsigned scalar = code < 0x10000 ? code : code - 0x10000;
            const wchar_t wide[] = {
                static_cast<wchar_t>(code < 0x10000 ? code : 0xD800 + (scalar >> 10)),
                static_cast<wchar_t>(0xDC00 + (scalar & 0x3FF)),
            };
            char encoded[4];
            const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide,
                code < 0x10000 ? 1 : 2, encoded, sizeof(encoded), nullptr, nullptr);
            Require(length > 0, "invalid fixture scalar");
            utf8.append(encoded, static_cast<size_t>(length));
            clusters.push_back({length, 1});
        }
        cairo_set_font_face(context, cairoFace_.get());
        cairo_set_font_size(context, size);
        cairo_show_text_glyphs(context, utf8.data(), static_cast<int>(utf8.size()), glyphs.data(),
            static_cast<int>(glyphs.size()), clusters.data(), static_cast<int>(clusters.size()),
            static_cast<cairo_text_cluster_flags_t>(0));
        Require(cairo_status(context) == CAIRO_STATUS_SUCCESS, "draw text");
    }

private:
    CComPtr<IDWriteFontFace> face_;
    Face cairoFace_;
    DWRITE_FONT_METRICS metrics_{};
};

cairo_status_t WritePdf(void* file, const unsigned char* bytes, unsigned int size)
{
    return std::fwrite(bytes, 1, size, static_cast<FILE*>(file)) == size ?
        CAIRO_STATUS_SUCCESS : CAIRO_STATUS_WRITE_ERROR;
}
}

int wmain(int argc, wchar_t** argv)
try {
    if (argc != 5)
        return 2;
    CComPtr<IDWriteFactory> factory;
    Require(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&factory.p))), "DirectWrite factory");
    const FixtureFont regular(*factory, argv[1]);
    const FixtureFont bold(*factory, argv[2]);
    const FixtureFont italic(*factory, argv[3]);

    FILE* file = nullptr;
    Require(_wfopen_s(&file, argv[4], L"wb") == 0, "open prototype output");
    const std::unique_ptr<FILE, decltype(&std::fclose)> output(file, std::fclose);
    FbePrint::PageOptions pageOptions;
    pageOptions.margins.inner = 21.0;
    const auto oddPage = FbePrint::MakePageGeometry(pageOptions, 1);
    const auto evenPage = FbePrint::MakePageGeometry(pageOptions, 2);
    Require(oddPage && evenPage, "invalid A5 page plan");
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create_for_stream(WritePdf, output.get(),
            oddPage->paper.width, oddPage->paper.height),
        cairo_surface_destroy);
    Require(cairo_surface_status(pdf.get()) == CAIRO_STATUS_SUCCESS, "PDF surface");
    cairo_pdf_surface_restrict_to_version(pdf.get(), CAIRO_PDF_VERSION_1_7);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()), cairo_destroy);
    const double odd = oddPage->left;
    const double even = evenPage->left;
    cairo_pdf_surface_add_outline(pdf.get(), CAIRO_PDF_OUTLINE_ROOT, u8"Текст", "page=1", {});
    cairo_pdf_surface_add_outline(pdf.get(), CAIRO_PDF_OUTLINE_ROOT, u8"Рисунок", "page=2", {});
    bold.Show(context.get(), U"Текст и шрифты", odd, 64, 16);
    regular.Show(context.get(), U"Ёж, їжак, ґанок. Łódź, příliš, café.", odd, 90, 11);
    italic.Show(context.get(), U"Дополнительная плоскость: 😀.", odd, 110, 11);
    cairo_show_page(context.get());
    bold.Show(context.get(), U"Таблица и рисунок", even, 64, 16);
    cairo_set_source_rgb(context.get(), 0.24, 0.42, 0.64);
    cairo_rectangle(context.get(), even, 90, 90, 30);
    cairo_fill(context.get());
    cairo_tag_begin(context.get(), CAIRO_TAG_LINK, "page=1");
    regular.Show(context.get(), U"К первой главе", even, 145, 11);
    cairo_tag_end(context.get(), CAIRO_TAG_LINK);
    cairo_show_page(context.get());
    Require(cairo_status(context.get()) == CAIRO_STATUS_SUCCESS, "emit pages");
    cairo_surface_finish(pdf.get());
    Require(cairo_surface_status(pdf.get()) == CAIRO_STATUS_SUCCESS && !std::fflush(output.get()),
        "finish PDF");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
