#pragma once

#include "../FBDoc.h"

namespace FbeScripts::DocumentSave {

inline void VerifyEncodedStream(MSXML2::IXMLDOMDocument2Ptr snapshot, IStream* stream)
{
    const auto original = FB::Doc::CreateDetachedScriptingXml();
    const _bstr_t xml = snapshot->xml;
    if (original->loadXML(xml) != VARIANT_TRUE) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    const auto encoded = FB::Doc::CreateDetachedScriptingXml();
    if (encoded->load(_variant_t(static_cast<IUnknown*>(stream))) != VARIANT_TRUE ||
        _bstr_t(encoded->xml) != _bstr_t(original->xml))
        CheckError(HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));
}

inline std::vector<unsigned char> Bytes(MSXML2::IXMLDOMDocument2Ptr snapshot, bool verifyEncoding = false)
{
    IStreamPtr stream;
    CheckError(::CreateStreamOnHGlobal(nullptr, TRUE, &stream));
    const HRESULT saved = snapshot->raw_save(_variant_t(static_cast<IUnknown*>(stream)));
    CheckError(FAILED(saved) && verifyEncoding ? HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) : saved);
    STATSTG stat = {};
    CheckError(stream->Stat(&stat, STATFLAG_NONAME));
    if (stat.cbSize.QuadPart < 0 || stat.cbSize.QuadPart > 512LL * 1024 * 1024) CheckError(E_OUTOFMEMORY);
    LARGE_INTEGER zero = {};
    CheckError(stream->Seek(zero, STREAM_SEEK_SET, nullptr));
    if (verifyEncoding) {
        VerifyEncodedStream(snapshot, stream);
        CheckError(stream->Seek(zero, STREAM_SEEK_SET, nullptr));
    }
    std::vector<unsigned char> bytes(static_cast<size_t>(stat.cbSize.QuadPart));
    ULONG read = 0;
    CheckError(stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read));
    if (read != bytes.size()) CheckError(HRESULT_FROM_WIN32(ERROR_READ_FAULT));
    return bytes;
}

}
