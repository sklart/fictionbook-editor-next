namespace {
namespace ScriptBinaries {
using Entry = FB::Doc::RecoveryBinaryEntry;

ULONG Size(const Entry& entry)
{
    const auto& payload = *entry.payload;
    if (payload.vt != (VT_ARRAY | VT_UI1) || !payload.parray || ::SafeArrayGetDim(payload.parray) != 1)
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    return payload.parray->rgsabound[0].cElements;
}

CString Hash(const Entry& entry)
{
    const ULONG size = Size(entry);
    if (size > INT_MAX) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    FbeScripts::Binary::Bytes bytes(entry.payload->parray);
    const BYTE empty = 0;
    const CString hash = FCCrypt::Get_SHA256(size ? bytes.data : &empty, static_cast<int>(size));
    if (hash.IsEmpty()) CheckError(E_FAIL);
    return hash;
}

bool ImagesOnly(const std::vector<CComVariant>& args)
{
    if (args.empty()) return false;
    const auto json = FbeScripts::BatchJson(args[0].bstrVal);
    using FbeScripts::ExtendedDialogs::Take;
    using FbeScripts::ExtendedDialogs::Text;
    using FbeRuntimeLocalization::JsonSkipValue;
    using FbeRuntimeLocalization::JsonSkipWhitespace;
    size_t cursor = 0;
    if (!Take(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (Take(json, cursor, L'}')) return false;
    CString field;
    if (!Text(json, cursor, field, 16) || field != L"imagesOnly" || !Take(json, cursor, L':')) CheckError(E_INVALIDARG);
    JsonSkipWhitespace(json, cursor);
    const size_t start = cursor;
    if (!JsonSkipValue(json, cursor)) CheckError(E_INVALIDARG);
    const auto value = json.substr(start, cursor - start);
    if ((value != L"true" && value != L"false") || !Take(json, cursor, L'}')) CheckError(E_INVALIDARG);
    return value == L"true";
}

CString DuplicateGroups(const FB::Doc::RecoveryBinarySnapshot& entries)
{
    std::map<CString, std::vector<std::vector<const Entry*>>> hashes;
    for (const auto& entry : entries) {
        auto& byHash = hashes[Hash(entry)];
        const auto group = std::find_if(byHash.begin(), byHash.end(), [&](const auto& members) {
            return FbeBinary::BinaryPayloadStore::EqualSnapshot(entry.payload, members.front()->payload);
        });
        if (group == byHash.end()) byHash.push_back({&entry});
        else group->push_back(&entry);
    }
    CString json = L"{\"schemaVersion\":1,\"groups\":[";
    bool first = true;
    for (const auto& item : hashes) for (const auto& group : item.second) {
        if (group.size() < 2) continue;
        if (!first) json += L',';
        first = false;
        json += L"{\"sha256\":" + JsonString(item.first) + L",\"ids\":[";
        for (size_t i = 0; i < group.size(); ++i) {
            if (i) json += L',';
            json += JsonString(group[i]->id);
        }
        json += L"]}";
    }
    return json + L"]}";
}

CString CoverList(const std::vector<FbeScripts::Binary::Cover>& covers)
{
    CString json = L"{\"schemaVersion\":1,\"covers\":[";
    bool first = true;
    for (const auto& cover : covers) {
        if (cover.value.Left(1) != L"#" || cover.value.GetLength() < 2) continue;
        if (!first) json += L',';
        first = false;
        json += L"{\"id\":" + JsonString(cover.value.Mid(1)) + L",\"source\":" +
            JsonString(cover.source ? L"src-title-info" : L"title-info") + L"}";
    }
    return json + L"]}";
}

CString Analyze(FB::Doc& doc, DISPID method, const std::vector<CComVariant>& args)
{
    using namespace FbeScripts;
    const auto document = doc.m_body.Document();
    if (method == GetCoverImage) return CoverList(Binary::Covers(document));
    FB::Doc::RecoveryBinarySnapshot entries;
    if (!doc.CaptureRecoveryBinaries(entries)) CheckError(E_FAIL);
    if (method == FindDuplicateBinaries) return DuplicateGroups(entries);
    if (method == ListBinaries) {
        CString json = L"{\"schemaVersion\":1,\"binaries\":[";
        const bool imagesOnly = ImagesOnly(args);
        bool first = true;
        for (const auto& entry : entries) {
            if (imagesOnly && entry.mime.Left(6).CompareNoCase(L"image/") != 0) continue;
            if (!first) json += L',';
            first = false;
            json += L"{\"id\":" + JsonString(entry.id) + L",\"contentType\":" +
                JsonString(entry.mime) + L",\"size\":" + ScriptBook::Number(Size(entry)) + L"}";
        }
        return json + L"]}";
    }
    const CString id(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
    if (id.IsEmpty() || !ExtendedDialogs::ValidText(id, 4096)) CheckError(E_INVALIDARG);
    const auto entry = std::find_if(entries.begin(), entries.end(), [&](const Entry& value) { return value.id == id; });
    if (entry == entries.end()) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
    if (method == GetBinaryHash) return Hash(*entry);
    const auto covers = Binary::Covers(document);
    std::vector<MSHTML::IHTMLElementPtr> locations;
    const auto references = Binary::FindReferences(document, id, covers, &locations);
    CString json = L"{\"schemaVersion\":1,\"id\":" + JsonString(id) + L",\"references\":[";
    for (size_t index = 0; index < locations.size(); ++index) {
        if (index) json += L',';
        const auto& element = locations[index];
        CString number;
        number.Format(L"%ld", element->sourceIndex);
        const MSHTML::IHTMLSelectElementPtr select(element);
        const auto cover = std::find_if(covers.begin(), covers.end(), [&](const auto& item) { return item.select == select; });
        const auto tag = CString(static_cast<LPCWSTR>(_bstr_t(element->tagName)));
        const auto css = CString(static_cast<LPCWSTR>(_bstr_t(element->className)));
        json += L"{\"element\":" + JsonString(tag) + L",\"id\":" +
            JsonString(CString(static_cast<LPCWSTR>(_bstr_t(element->id)))) + L",\"className\":" + JsonString(css) +
            L",\"sourceIndex\":" + number;
        if (cover != covers.end()) json += L",\"cover\":" + JsonString(cover->source ? L"src-title-info" : L"title-info");
        json += L"}";
    }
    return json + L"],\"unknown\":" + (references.unknown ? L"true}" : L"false}");
}

struct BinaryPropertyEdit {
    FB::Doc* owner;
    GUID identity;
    MSHTML::IHTMLDocument2Ptr document;
    FB::Doc::UndoSavepoints baseline;
    std::function<void(bool)> change;
    bool before = true, savedBefore = true, recoveryBefore = true;
    bool savedKnown, recoveryKnown;

    BinaryPropertyEdit(FB::Doc& doc, std::function<void(bool)> edit)
        : owner(&doc), identity(doc.ClipboardIdentity()), document(doc.m_body.Document()),
          baseline(doc.CaptureUndoSavepoints()), change(std::move(edit)), savedKnown(baseline.clean),
          recoveryKnown(baseline.recoveryClean) {}

    void Apply(bool undo)
    {
        if (FB::Doc::BinaryOwner(identity) != owner || FB::Doc::m_active_doc != owner ||
            owner->m_body.Document() != document) CheckError(E_UNEXPECTED);
        const auto live = owner->CaptureUndoSavepoints();
        if (live.clean) {
            baseline.savedVersion = live.savedVersion;
            baseline.savedHtml = live.savedHtml;
            baseline.hasSaved = live.hasSaved;
            savedKnown = true;
            savedBefore = before;
        }
        if (live.recoveryClean) {
            baseline.recoveryVersion = live.recoveryVersion;
            baseline.recoveryHtml = live.recoveryHtml;
            baseline.hasRecovery = live.hasRecovery;
            recoveryKnown = true;
            recoveryBefore = before;
        }
        change(undo);
        owner->m_body.MarkDescriptionFormChanged();
        auto target = baseline;
        target.clean = savedKnown && savedBefore == undo;
        target.recoveryClean = recoveryKnown && recoveryBefore == undo;
        target.reconcile = undo && baseline.reconcile;
        const auto version = owner->m_body.GetVersionNumber();
        if (!target.clean && target.savedVersion == version) target.savedVersion = -1;
        if (!target.recoveryClean && target.recoveryVersion == version) target.recoveryVersion = -1;
        if (target.clean) owner->m_body.ResetFormChanged();
        if (target.recoveryClean) owner->m_body.ResetFormCP();
        owner->RestoreUndoSavepoints(target);
        before = undo;
    }
};

void ApplyEdit(FB::Doc& doc, std::function<void(bool)> change)
{
    const auto edit = std::make_shared<BinaryPropertyEdit>(doc, std::move(change));
    CComPtr<IOleUndoManager> manager;
    IServiceProviderPtr services(edit->document);
    CheckError(services->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager)));
    CheckError(FbeImage::CommitBinaryEdit(edit->document->Script, manager, [edit](bool undo) { edit->Apply(undo); }));
}

CString IdArgument(const CComVariant& arg)
{
    const CString id(arg.bstrVal, ::SysStringLen(arg.bstrVal));
    if (id.IsEmpty() || !FbeScripts::ExtendedDialogs::ValidText(id, 4096)) CheckError(E_INVALIDARG);
    return id;
}

void Rename(FB::Doc& doc, const std::vector<CComVariant>& args)
{
    const CString oldId = IdArgument(args[0]), newId = IdArgument(args[1]);
    if (!FbeBinary::IsValidXmlId(newId)) CheckError(E_INVALIDARG);
    const auto document = doc.m_body.Document();
    const auto objects = FbeScripts::Binary::Objects(document);
    const auto binary = std::find_if(objects.begin(), objects.end(), [&](const auto& item) { return item.id == oldId; });
    if (binary == objects.end()) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
    if (oldId == newId) return;
    if (std::count_if(objects.begin(), objects.end(), [&](const auto& item) { return item.id == oldId || item.id == newId; }) != 1 ||
        FBELinkNavigation::FindTargetElement(document, newId)) CheckError(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS));
    const IDispatchPtr script(document->Script);
    CComDispatchDriver dispatch(script);
    CComVariant id(oldId), edits;
    CheckError(dispatch.Invoke1(L"CollectBinaryReferenceEdits", &id, &edits));
    if (edits.vt != VT_DISPATCH || !edits.pdispVal) CheckError(E_UNEXPECTED);
    const auto element = binary->element;
    ApplyEdit(doc, [script, element, oldId, newId, edits, &doc](bool undo) {
        const auto& id = undo ? oldId : newId;
        CComVariant parameters[] = {CComVariant(undo), edits, CComVariant(id), CComVariant(static_cast<IDispatch*>(element.GetInterfacePtr()))};
        CComDispatchDriver dispatch(script);
        CComVariant result;
        CheckError(dispatch.InvokeN(L"apiRenameBinary", parameters, _countof(parameters), &result));
        if (result.vt != VT_BOOL || result.boolVal != VARIANT_TRUE) CheckError(E_FAIL);
        doc.ReconcileBinaryStore();
    });
}

void ChangeCover(FB::Doc& doc, bool add, const std::vector<CComVariant>& args)
{
    using FbeScripts::Binary::Cover;
    const CString id = args.empty() ? CString() : IdArgument(args[0]);
    const CString target = id.IsEmpty() ? CString() : L"#" + id;
    const auto document = doc.m_body.Document();
    const IDispatchPtr script(document->Script);
    const auto covers = FbeScripts::Binary::Covers(document);
    std::vector<Cover> affected;
    MSHTML::IHTMLDOMNodePtr row, position, parent;
    if (add) {
        doc.ReconcileBinaryStore();
        const auto* binary = doc.m_binaryStore.Find(id);
        if (!binary) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
        if (!binary->image) CheckError(E_INVALIDARG);
        if (std::any_of(covers.begin(), covers.end(), [&](const Cover& cover) { return !cover.source && cover.value == target; })) return;
        const auto vacant = std::find_if(covers.begin(), covers.end(), [](const Cover& cover) { return !cover.source && cover.value.IsEmpty(); });
        if (vacant != covers.end()) affected.push_back(*vacant);
        else {
            const auto last = std::find_if(covers.rbegin(), covers.rend(), [](const Cover& cover) { return !cover.source; });
            if (last == covers.rend()) CheckError(E_UNEXPECTED);
            const auto previous = MSHTML::IHTMLElementPtr(last->select)->parentElement;
            const MSHTML::IHTMLDOMNodePtr previousNode(previous);
            parent = previousNode->parentNode;
            position = previousNode->nextSibling;
            CComVariant source(static_cast<IDispatch*>(previous.GetInterfacePtr())), clone;
            CheckError(CComDispatchDriver(script).Invoke1(L"apiCreateCoverRow", &source, &clone));
            if (clone.vt != VT_DISPATCH || !clone.pdispVal) CheckError(E_UNEXPECTED);
            row = clone.pdispVal;
            const auto controls = MSHTML::IHTMLElement2Ptr(clone.pdispVal)->getElementsByTagName(L"SELECT");
            if (controls->length != 1) CheckError(E_UNEXPECTED);
            affected.push_back({MSHTML::IHTMLSelectElementPtr(controls->item(0)), CString(), false});
        }
    } else for (const auto& cover : covers) {
        if (!cover.value.IsEmpty() && (target.IsEmpty() || cover.value == target)) affected.push_back(cover);
    }
    if (affected.empty()) return;
    ApplyEdit(doc, [script, affected, row, parent, position, target, add](bool undo) {
        CComDispatchDriver dispatch(script);
        if (row && !undo && row->parentNode != parent) {
            if (position && position->parentNode == parent) parent->insertBefore(row, position.GetInterfacePtr());
            else parent->appendChild(row);
        }
        if (row && undo && row->parentNode == parent) parent->removeChild(row);
        if (row) {
            CComVariant group(static_cast<IDispatch*>(parent.GetInterfacePtr()));
            CheckError(dispatch.Invoke1(L"PutSpacers", &group));
            CheckError(dispatch.Invoke0(L"FillCoverList"));
        }
        if (!row || !undo) for (const auto& cover : affected) {
            const CString value = undo ? cover.value : (add ? target : CString());
            cover.select->value = _bstr_t(value.GetString());
            if (CString(static_cast<LPCWSTR>(_bstr_t(cover.select->value))) != value) CheckError(E_FAIL);
        }
        CheckError(dispatch.Invoke0(L"DescriptionUpdateCover"));
    });
}
}
}
