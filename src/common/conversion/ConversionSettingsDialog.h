#pragma once

#include <oaidl.h>

// Optional settings surface for a converter with an existing options dialog.
MIDL_INTERFACE("EB02B469-F099-4776-9214-114523B591B0")
IFBEConversionSettingsDialog : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE ShowConversionSettings(LONGLONG owner) = 0;
};
