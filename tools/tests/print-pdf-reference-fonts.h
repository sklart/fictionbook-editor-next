#pragma once

#include "../../src/export-pdf/PrintPdfWriter.h"
#include "../../src/export-pdf/PrintProfile.h"

#include <atlcom.h>
#include <filesystem>

namespace {

class ReferenceFontFiles : public ATL::CComObjectRootEx<ATL::CComMultiThreadModel>, public IDWriteFontFileEnumerator {
public:
    BEGIN_COM_MAP(ReferenceFontFiles)
        COM_INTERFACE_ENTRY(IDWriteFontFileEnumerator)
    END_COM_MAP()

    ATL::CComPtr<IDWriteFactory> factory;
    std::vector<std::filesystem::path> paths;

    HRESULT STDMETHODCALLTYPE MoveNext(BOOL* available) override
    {
        current_.Release();
        *available = next_ < paths.size();
        if (!*available)
            return S_OK;
        const auto hr = factory->CreateFontFileReference(paths[next_].c_str(), nullptr, &current_);
        if (SUCCEEDED(hr))
            ++next_;
        return hr;
    }

    HRESULT STDMETHODCALLTYPE GetCurrentFontFile(IDWriteFontFile** file) override
    {
        return current_ ? current_.CopyTo(file) : E_FAIL;
    }

private:
    std::size_t next_ = 0;
    ATL::CComPtr<IDWriteFontFile> current_;
};

class ReferenceFontLoader : public ATL::CComObjectRootEx<ATL::CComMultiThreadModel>, public IDWriteFontCollectionLoader {
public:
    BEGIN_COM_MAP(ReferenceFontLoader)
        COM_INTERFACE_ENTRY(IDWriteFontCollectionLoader)
    END_COM_MAP()

    std::vector<std::filesystem::path> paths;

    HRESULT STDMETHODCALLTYPE CreateEnumeratorFromKey(IDWriteFactory* factory, const void* key,
        UINT32 keySize, IDWriteFontFileEnumerator** enumerator) override
    try {
        *enumerator = nullptr;
        if (!key || keySize != 1 || *static_cast<const unsigned char*>(key) != 0)
            return E_INVALIDARG;
        auto* instance = new ATL::CComObjectNoLock<ReferenceFontFiles>;
        ATL::CComPtr<IDWriteFontFileEnumerator> files(instance);
        instance->factory = factory;
        instance->paths = paths;
        *enumerator = files.Detach();
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }
};

bool CheckReferenceFonts(const std::filesystem::path& directory, const std::filesystem::path& output)
{
    using namespace FbePrint;
    ATL::CComPtr<IDWriteFactory> factory;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&factory.p))))
        return false;
    auto* instance = new ATL::CComObjectNoLock<ReferenceFontLoader>;
    const ATL::CComPtr<IDWriteFontCollectionLoader> loader(instance);
    for (const std::wstring_view base : {L"DejaVuSans", L"DejaVuSansMono", L"DejaVuSerif"}) {
        const bool serif = base == L"DejaVuSerif";
        for (const auto* suffix : {L"", L"-Bold", serif ? L"-Italic" : L"-Oblique",
            serif ? L"-BoldItalic" : L"-BoldOblique"})
            instance->paths.push_back(directory / (std::wstring(base) + suffix + L".ttf"));
    }
    if (FAILED(factory->RegisterFontCollectionLoader(loader)))
        return false;
    const unsigned char key = 0;
    ATL::CComPtr<IDWriteFontCollection> collection;
    auto hr = factory->CreateCustomFontCollection(loader, &key, sizeof(key), &collection);
    if (SUCCEEDED(hr)) {
        using Kind = PrintNodeKind;
        const PrintNode book{Kind::Book, L"FictionBook", {}, {}, {
            {Kind::Body, L"body", {}, {}, {
                {Kind::Section, L"section", {}, {}, {
                    {Kind::Title, L"title", {}, {}, {
                        {Kind::Paragraph, L"p", {}, {}, {{Kind::Text, {}, L"Заголовок", {}, {}}}},
                    }},
                    {Kind::Paragraph, L"p", {}, {}, {
                        {Kind::Text, {}, L"Книга небез\u2011розривна. ", {}, {}},
                        {Kind::Strong, L"strong", {}, {}, {{Kind::Text, {}, L"Жирний", {}, {}}}},
                        {Kind::Text, {}, L" ", {}, {}},
                        {Kind::Emphasis, L"emphasis", {}, {}, {{Kind::Text, {}, L"Курсив", {}, {}}}},
                        {Kind::Text, {}, L" ", {}, {}},
                        {Kind::Strong, L"strong", {}, {}, {
                            {Kind::Emphasis, L"emphasis", {}, {}, {{Kind::Text, {}, L"Разом", {}, {}}}},
                        }},
                        {Kind::Text, {}, L" ", {}, {}},
                        {Kind::Code, L"code", {}, {}, {{Kind::Text, {}, L"code(42)", {}, {}}}},
                    }},
                }},
            }},
        }};
        auto options = DefaultBookLayout();
        options.text.family = L"DejaVu Serif";
        options.headingFont.family = L"DejaVu Sans";
        options.text.codeFamily = L"DejaVu Sans Mono";
        PrintBookPlan plan;
        hr = LayoutPrintBook(*factory, collection, book, options, plan);
        if (SUCCEEDED(hr))
            hr = CheckPrintFontEmbedding(*factory, plan);
        if (SUCCEEDED(hr))
            hr = WritePrintPdf(plan, output.c_str(), false);
    }
    collection.Release();
    return SUCCEEDED(factory->UnregisterFontCollectionLoader(loader)) && SUCCEEDED(hr);
}

}
