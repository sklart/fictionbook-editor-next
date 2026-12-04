#pragma once

#include <atlbase.h>
#include <oaidl.h>

// Optional extension on a v2 host. The caller owns the returned BSTR.
// S_FALSE asks the plug-in to select the source as usual.
MIDL_INTERFACE("92F969AE-724F-4F85-B082-52EC3E674A4E")
IFBEExplicitImportSource : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetImportSource(BSTR* path, BOOL* showOptions) = 0;
};

namespace FbeConversion {

inline constexpr ULONGLONG ExplicitImportSourceCapability = 1;

inline HRESULT ReadImportSource(IUnknown* host, ATL::CComBSTR& path, BOOL& showOptions)
{
    ATL::CComPtr<IFBEExplicitImportSource> source;
    const auto hr = host->QueryInterface(IID_PPV_ARGS(&source));
    if (hr == E_NOINTERFACE) return S_FALSE;
    if (FAILED(hr)) return hr;
    return source->GetImportSource(&path, &showOptions);
}

}
