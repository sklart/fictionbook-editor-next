#pragma once

#include <atlbase.h>
#include <oaidl.h>

// Optional v2 host extension. Returned path is owned by the caller.
MIDL_INTERFACE("165DC7FF-E30C-4D47-91C0-84DB8FB462A7")
IFBEExplicitExportTarget : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetExportTarget(BSTR* path) = 0;
};

namespace FbeConversion {

inline constexpr ULONGLONG ExplicitExportTargetCapability = 2;

inline HRESULT ReadExportTarget(IUnknown* host, ATL::CComBSTR& path)
{
    ATL::CComPtr<IFBEExplicitExportTarget> target;
    const auto hr = host->QueryInterface(IID_PPV_ARGS(&target));
    if (hr == E_NOINTERFACE) return S_FALSE;
    if (FAILED(hr)) return hr;
    const auto result = target->GetExportTarget(&path);
    if (result == S_OK && !path.Length()) return E_INVALIDARG;
    return result;
}

}
