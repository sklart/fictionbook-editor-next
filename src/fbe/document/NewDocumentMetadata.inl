// Included by FBDoc.cpp. Uses the same embedded resource and schema cache as
// the editor's normal new-document and validation paths.
static MSXML2::IXMLDOMSchemaCollection2Ptr FictionBookSchemaCacheForCurrentThread();

namespace NewDocumentMetadata
{
namespace
{
constexpr DWORD SourceLimit = 2 * 1024 * 1024;
constexpr int SnapshotLimit = 256 * 1024;
constexpr int EncodedLimit = (SnapshotLimit + 2) / 3 * 4;
constexpr wchar_t Namespaces[] = L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0' "
    L"xmlns:xlink='http://www.w3.org/1999/xlink' xmlns:xs='http://www.w3.org/2001/XMLSchema'";

IStreamPtr ByteStream(const void* bytes, DWORD size)
{
    IStreamPtr stream;
    CheckError(::CreateStreamOnHGlobal(nullptr, TRUE, &stream));
    ULONG written = 0;
    CheckError(stream->Write(bytes, size, &written));
    if(written != size) CheckError(STG_E_WRITEFAULT);
    CheckError(stream->Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr));
    return stream;
}

IStreamPtr EmbeddedBook()
{
    const HINSTANCE module = _Module.GetModuleInstance();
    const HRSRC resource = ::FindResourceW(module, MAKEINTRESOURCEW(IDR_NEW_DOCUMENT_FB2), RT_RCDATA);
    if(!resource) CheckError(HRESULT_FROM_WIN32(ERROR_RESOURCE_DATA_NOT_FOUND));
    const DWORD size = ::SizeofResource(module, resource);
    const HGLOBAL loaded = ::LoadResource(module, resource);
    const void* bytes = loaded ? ::LockResource(loaded) : nullptr;
    if(!size || !bytes) CheckError(HRESULT_FROM_WIN32(ERROR_RESOURCE_DATA_NOT_FOUND));
    return ByteStream(bytes, size);
}

MSXML2::IXMLDOMDocument2Ptr NewDom()
{
    auto doc = Doc::CreateDetachedScriptingXml(false);
    doc->setProperty(L"SelectionNamespaces", _variant_t(Namespaces));
    return doc;
}

MSXML2::IXMLDOMDocument2Ptr ParseStream(IStream* stream)
{
    auto doc = NewDom();
    if(doc->load(_variant_t(static_cast<IUnknown*>(stream))) == VARIANT_FALSE) CheckError(E_INVALIDARG);
    return doc;
}

std::string Utf8(const _bstr_t& text, int limit)
{
    const auto length = static_cast<int>(text.length());
    const auto* input = static_cast<const wchar_t*>(text);
    const int size = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, length, nullptr, 0, nullptr, nullptr);
    if(size > limit) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    if(size <= 0) CheckError(E_INVALIDARG);
    std::string bytes(static_cast<size_t>(size), '\0');
    if(::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, length, bytes.data(), size, nullptr, nullptr) != size)
        CheckError(E_INVALIDARG);
    return bytes;
}

bool Language(const CString& value)
{
    // XML Schema language syntax: a 1–8 letter primary subtag and optional
    // 1–8 alphanumeric subtags. The book schema itself accepts any string.
    int partLength = 0;
    bool primary = true;
    for(int i = 0; i < value.GetLength(); ++i) {
        const auto c = value[i];
        if(c == L'-') {
            if(!partLength) return false;
            primary = false;
            partLength = 0;
        } else {
            const bool letter = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
            if((!letter && (primary || c < L'0' || c > L'9')) || ++partLength > 8) return false;
        }
    }
    return partLength != 0;
}

MSXML2::IXMLDOMNodePtr Element(MSXML2::IXMLDOMDocument2* owner, const wchar_t* name)
{
    return owner->createNode(_variant_t(static_cast<long>(MSXML2::NODE_ELEMENT)), name, FBNS);
}

void Insert(MSXML2::IXMLDOMNode* parent, MSXML2::IXMLDOMNode* node, MSXML2::IXMLDOMNode* before = nullptr)
{
    if(before) parent->insertBefore(node, _variant_t(static_cast<IDispatch*>(before)));
    else parent->appendChild(node);
}

void Copy(MSXML2::IXMLDOMDocument2* owner, MSXML2::IXMLDOMNode* parent, MSXML2::IXMLDOMNode* node, MSXML2::IXMLDOMNode* before = nullptr)
{
    // MSXML on Win7 implements deep import. Shallow import is not required.
    MSXML2::IXMLDOMDocument3Ptr importer(owner);
    Insert(parent, importer->importNode(node, VARIANT_TRUE), before);
}

void CopyList(MSXML2::IXMLDOMDocument2* owner, MSXML2::IXMLDOMNode* parent, MSXML2::IXMLDOMNode* source,
    const wchar_t* xpath, MSXML2::IXMLDOMNode* before = nullptr)
{
    const auto nodes = source->selectNodes(xpath);
    for(MSXML2::IXMLDOMNodePtr node = nodes->nextNode(); node; node = nodes->nextNode())
        Copy(owner, parent, node, before);
}

void CopyLeaf(MSXML2::IXMLDOMDocument2* owner, MSXML2::IXMLDOMNode* parent, MSXML2::IXMLDOMNode* source, const wchar_t* name)
{
    auto target = Element(owner, name);
    target->text = source->text;
    if(const auto language = source->selectSingleNode(L"@xml:lang")) {
        const CString value(static_cast<const wchar_t*>(language->text));
        if(Language(value)) target->attributes->setNamedItem(
            MSXML2::IXMLDOMDocument3Ptr(owner)->importNode(language, VARIANT_TRUE));
    }
    parent->appendChild(target);
}

void CopyAuthors(MSXML2::IXMLDOMDocument2* owner, MSXML2::IXMLDOMNode* parent, MSXML2::IXMLDOMNode* source, bool& usedDefaults)
{
    const auto authors = source->selectNodes(L"fb:author");
    for(MSXML2::IXMLDOMNodePtr author = authors->nextNode(); author; author = authors->nextNode()) {
        const auto first = author->selectSingleNode(L"fb:first-name[not(*)]");
        const auto last = author->selectSingleNode(L"fb:last-name[not(*)]");
        const auto nickname = author->selectSingleNode(L"fb:nickname[not(*)]");
        if((!first || !last) && !nickname) { usedDefaults = true; continue; }
        auto target = Element(owner, L"author");
        if(first && last) {
            CopyLeaf(owner, target, first, L"first-name");
            if(const auto middle = author->selectSingleNode(L"fb:middle-name[not(*)]"))
                CopyLeaf(owner, target, middle, L"middle-name");
            CopyLeaf(owner, target, last, L"last-name");
        }
        if(nickname) CopyLeaf(owner, target, nickname, L"nickname");
        for(const auto* name : { L"home-page", L"email" }) {
            CString xpath;
            xpath.Format(L"fb:%s[not(*)]", name);
            const auto contacts = author->selectNodes(xpath.GetString());
            for(MSXML2::IXMLDOMNodePtr entry = contacts->nextNode(); entry; entry = contacts->nextNode()) {
                auto contact = Element(owner, name);
                contact->text = entry->text;
                target->appendChild(contact);
            }
        }
        parent->appendChild(target);
    }
}

bool HistorySupported(MSXML2::IXMLDOMNode* history)
{
    if(history->selectSingleNode(L".//processing-instruction() | descendant-or-self::*"
        L"[namespace-uri()!='http://www.gribuser.ru/xml/fictionbook/2.0' or local-name()='image' or @id or @xml:id]"))
        return false;
    const auto links = history->selectNodes(L".//@xlink:href");
    for(MSXML2::IXMLDOMNodePtr link = links->nextNode(); link; link = links->nextNode()) {
        CString value(static_cast<const wchar_t*>(link->text));
        value.Trim();
        if(value.Left(8).CompareNoCase(L"https://") != 0 && value.Left(7).CompareNoCase(L"http://") != 0)
            return false;
    }
    return true;
}

MSXML2::IXMLDOMDocument2Ptr Normalize(MSXML2::IXMLDOMNode* source, bool fromFile, bool& usedDefaults)
{
    auto snapshot = NewDom();
    if(snapshot->loadXML(L"<description xmlns='http://www.gribuser.ru/xml/fictionbook/2.0'>"
        L"<title-info/><document-info/></description>") == VARIANT_FALSE) CheckError(E_FAIL);
    const auto title = snapshot->selectSingleNode(L"/fb:description/fb:title-info");
    const auto document = snapshot->selectSingleNode(L"/fb:description/fb:document-info");
    if(const auto input = source->selectSingleNode(L"fb:title-info")) {
        std::set<std::wstring> knownGenres;
        if(fromFile) {
            const auto genres = NewDom();
            if(genres->load(_variant_t(U::GetProgDirFile(L"FictionBookGenres.xsd").GetString())) == VARIANT_FALSE)
                CheckError(E_FAIL);
            const auto values = genres->selectNodes(L"/xs:schema/xs:simpleType[@name='genreType']/xs:restriction/xs:enumeration/@value");
            for(MSXML2::IXMLDOMNodePtr entry = values->nextNode(); entry; entry = values->nextNode())
                knownGenres.emplace(static_cast<const wchar_t*>(entry->text));
            if(knownGenres.empty()) CheckError(E_FAIL);
        }
        const auto items = input->selectNodes(L"fb:genre[not(*)]");
        for(MSXML2::IXMLDOMNodePtr entry = items->nextNode(); entry; entry = items->nextNode()) {
            CString value(static_cast<const wchar_t*>(entry->text));
            value.Trim();
            if(value.IsEmpty() || (fromFile && !knownGenres.count(value.GetString()))) {
                usedDefaults = true;
                continue;
            }
            auto genre = Element(snapshot, L"genre");
            genre->text = _bstr_t(value.GetString());
            if(const auto match = entry->selectSingleNode(L"@match")) {
                CString percent(static_cast<const wchar_t*>(match->text));
                percent.Trim();
                if(!percent.IsEmpty() && percent.SpanIncluding(L"0123456789") == percent &&
                   percent.GetLength() <= 3 && _wtoi(percent) <= 100)
                    genre->attributes->setNamedItem(MSXML2::IXMLDOMDocument3Ptr(snapshot)->importNode(match, VARIANT_TRUE));
                else usedDefaults = true;
            }
            title->appendChild(genre);
        }
        if(const auto lang = input->selectSingleNode(L"fb:lang[not(*)]")) {
            CString value(static_cast<const wchar_t*>(lang->text));
            value.Trim();
            if(Language(value)) {
                const auto node = Element(snapshot, L"lang");
                node->text = _bstr_t(value.GetString());
                title->appendChild(node);
            } else usedDefaults = true;
        }
    }
    if(!title->selectSingleNode(L"fb:genre") || !title->selectSingleNode(L"fb:lang")) usedDefaults = true;
    if(const auto input = source->selectSingleNode(L"fb:document-info")) {
        CopyAuthors(snapshot, document, input, usedDefaults);
        const auto urls = input->selectNodes(L"fb:src-url[not(*)]");
        for(MSXML2::IXMLDOMNodePtr url = urls->nextNode(); url; url = urls->nextNode()) {
            auto target = Element(snapshot, L"src-url");
            target->text = url->text;
            document->appendChild(target);
        }
        if(const auto ocr = input->selectSingleNode(L"fb:src-ocr[not(*)]")) CopyLeaf(snapshot, document, ocr, L"src-ocr");
        const auto history = input->selectNodes(L"fb:history");
        if(history->length > 1) throw ImportResult::UnsupportedHistory;
        if(const auto entry = history->nextNode()) {
            if(!HistorySupported(entry)) throw ImportResult::UnsupportedHistory;
            Copy(snapshot, document, entry);
        }
    }
    return snapshot;
}

MSXML2::IXMLDOMDocument2Ptr Candidate(IStream* builtIn, MSXML2::IXMLDOMDocument2* snapshot)
{
    const auto book = ParseStream(builtIn);
    const auto title = book->selectSingleNode(L"/fb:FictionBook/fb:description/fb:title-info");
    const auto document = book->selectSingleNode(L"/fb:FictionBook/fb:description/fb:document-info");
    if(!title || !document) CheckError(E_FAIL);
    const auto sourceTitle = snapshot->selectSingleNode(L"/fb:description/fb:title-info");
    const auto sourceDocument = snapshot->selectSingleNode(L"/fb:description/fb:document-info");
    if(!sourceTitle || !sourceDocument) CheckError(E_INVALIDARG);
    if(sourceTitle->selectSingleNode(L"fb:genre")) {
        title->removeChild(title->selectSingleNode(L"fb:genre"));
        CopyList(book, title, sourceTitle, L"fb:genre", title->selectSingleNode(L"fb:author"));
    }
    if(const auto lang = sourceTitle->selectSingleNode(L"fb:lang"))
        title->selectSingleNode(L"fb:lang")->text = lang->text;
    if(sourceDocument->selectSingleNode(L"fb:author")) {
        document->removeChild(document->selectSingleNode(L"fb:author"));
        CopyList(book, document, sourceDocument, L"fb:author", document->selectSingleNode(L"fb:date"));
    }
    CopyList(book, document, sourceDocument, L"fb:src-url | fb:src-ocr", document->selectSingleNode(L"fb:id"));
    if(const auto history = sourceDocument->selectSingleNode(L"fb:history")) {
        document->removeChild(document->selectSingleNode(L"fb:history"));
        Copy(book, document, history);
        document->selectSingleNode(L"fb:history")->appendChild(Element(book, L"p"));
    }
    const auto schemas = FictionBookSchemaCacheForCurrentThread();
    book->schemas = _variant_t(static_cast<IDispatch*>(schemas.GetInterfacePtr()));
    const auto error = book->validate();
    if(!error || error->errorCode != 0) CheckError(E_INVALIDARG);
    return book;
}

IStreamPtr FromSnapshot(IStream* builtIn, const CString& value)
{
    try {
        if(value.IsEmpty() || value.GetLength() > EncodedLimit) return nullptr;
        const CStringA encoded(value);
        if(encoded.GetLength() % 4 != 0 ||
           encoded.SpanIncluding("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") != encoded)
            return nullptr;
        int length = ATL::Base64DecodeGetRequiredLength(encoded.GetLength());
        std::vector<BYTE> bytes(static_cast<size_t>(length));
        if(!ATL::Base64Decode(encoded.GetString(), encoded.GetLength(), bytes.data(), &length) ||
           length <= 0 || length > SnapshotLimit) return nullptr;
        const auto input = ParseStream(ByteStream(bytes.data(), static_cast<DWORD>(length)));
        const auto description = input->selectSingleNode(L"/fb:description");
        if(!description) return nullptr;
        bool usedDefaults = false;
        const auto clean = Normalize(description, false, usedDefaults);
        const auto book = Candidate(builtIn, clean);
        const auto utf8 = Utf8(book->xml, SourceLimit);
        return ByteStream(utf8.data(), static_cast<DWORD>(utf8.size()));
    } catch(const _com_error&) {
        return nullptr;
    } catch(ImportResult) {
        return nullptr;
    }
}
}

ImportResult Import(const CString& path, CString& snapshot, bool& usedDefaults)
{
    IStreamPtr source;
    try {
        std::wstring name(path.GetString());
        if(name.rfind(LR"(\\?\)", 0) == 0) name.erase(0, 4);
        const auto input = std::filesystem::path(name).lexically_normal();
        const auto root = input.root_path().native();
        if(!input.is_absolute() || root.size() != 3 || root[1] != L':' || root[2] != L'\\')
            return ImportResult::Unreadable;
        const UINT type = ::GetDriveTypeW(root.c_str());
        if(type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_CDROM && type != DRIVE_RAMDISK)
            return ImportResult::Unreadable;
        const FbeProfile::ProfileFiles::Directory directory(input.parent_path());
        const auto file = directory.Open(input.filename().native(), GENERIC_READ, FILE_SHARE_READ);
        LARGE_INTEGER size{};
        if(!::GetFileSizeEx(file.get(), &size) || size.QuadPart <= 0) return ImportResult::Unreadable;
        if(size.QuadPart > SourceLimit) return ImportResult::TooLarge;
        std::vector<BYTE> bytes(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if(!::ReadFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) ||
           read != bytes.size()) return ImportResult::Unreadable;
        source = ByteStream(bytes.data(), read);
    } catch(const _com_error&) { return ImportResult::Unreadable; }

    try {
        const auto input = ParseStream(source);
        const auto description = input->selectSingleNode(L"/fb:FictionBook/fb:description");
        if(!description) return ImportResult::Invalid;
        bool defaults = false;
        const auto normalized = Normalize(description, true, defaults);
        const auto data = Utf8(normalized->xml, SnapshotLimit);
        int size = ATL::Base64EncodeGetRequiredLength(static_cast<int>(data.size()), ATL_BASE64_FLAG_NOCRLF);
        CStringA encoded;
        const BOOL written = ATL::Base64Encode(reinterpret_cast<const BYTE*>(data.data()), static_cast<int>(data.size()),
            encoded.GetBuffer(size), &size, ATL_BASE64_FLAG_NOCRLF);
        encoded.ReleaseBuffer(written ? size : 0);
        if(!written) return ImportResult::Invalid;
        Candidate(EmbeddedBook(), normalized);
        snapshot = CString(encoded);
        usedDefaults = defaults;
        return ImportResult::Ok;
    } catch(ImportResult error) {
        return error;
    } catch(const _com_error& error) {
        return error.Error() == HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE) ? ImportResult::TooLarge : ImportResult::Invalid;
    }
}
}
