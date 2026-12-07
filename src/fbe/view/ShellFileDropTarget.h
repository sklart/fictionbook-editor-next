#pragma once

#include <atlbase.h>
#include <atlcom.h>
#include <ole2.h>
#include <shellapi.h>
#include <mshtmhst.h>

namespace FbeShellDrop {

// Keep the control's own target for text and internal editor drags. Explorer
// supplies filesystem paths separately as CF_HDROP.
class FileDropTarget :
    public ATL::CComObjectRootEx<ATL::CComSingleThreadModel>,
    public IDropTarget
{
public:
    BEGIN_COM_MAP(FileDropTarget)
        COM_INTERFACE_ENTRY(IDropTarget)
    END_COM_MAP()

    static HRESULT Create(HWND frame, IDropTarget* native, IDropTarget** target)
    {
        *target = nullptr;
        ATL::CComObject<FileDropTarget>* result = nullptr;
        const HRESULT hr = ATL::CComObject<FileDropTarget>::CreateInstance(&result);
        if (FAILED(hr)) return hr;
        result->m_frame = frame;
        result->m_native = native;
        result->AddRef();
        *target = result;
        return S_OK;
    }

    STDMETHOD(DragEnter)(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override
    {
        if (!effect) return E_POINTER;
        FORMATETC format = FileFormat();
        m_files = data && data->QueryGetData(&format) == S_OK;
        if (!m_files && m_native) return m_native->DragEnter(data, keys, point, effect);
        *effect &= m_files ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHOD(DragOver)(DWORD keys, POINTL point, DWORD* effect) override
    {
        if (!effect) return E_POINTER;
        if (!m_files && m_native) return m_native->DragOver(keys, point, effect);
        *effect &= m_files ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHOD(DragLeave)() override
    {
        const bool forward = !m_files && m_native;
        m_files = false;
        return forward ? m_native->DragLeave() : S_OK;
    }

    STDMETHOD(Drop)(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override
    {
        if (!effect) return E_POINTER;
        const bool files = m_files;
        m_files = false;
        if (!files && m_native) return m_native->Drop(data, keys, point, effect);

        const bool canCopy = (*effect & DROPEFFECT_COPY) != 0;
        *effect = DROPEFFECT_NONE;
        if (!files || !data || !canCopy) return S_OK;

        FORMATETC format = FileFormat();
        STGMEDIUM medium{};
        const HRESULT hr = data->GetData(&format, &medium);
        if (FAILED(hr)) return hr;
        // The data object owns its medium. Pass an independent copy to the
        // existing window-message handler after the OLE drop has returned.
        const auto drop = medium.tymed == TYMED_HGLOBAL && medium.hGlobal ?
            static_cast<HDROP>(::OleDuplicateData(medium.hGlobal, CF_HDROP, 0)) : nullptr;
        ::ReleaseStgMedium(&medium);
        if (!drop) return E_OUTOFMEMORY;
        if (!::PostMessageW(m_frame, WM_DROPFILES, reinterpret_cast<WPARAM>(drop), 0)) {
            const DWORD error = ::GetLastError();
            ::DragFinish(drop);
            return HRESULT_FROM_WIN32(error);
        }
        *effect = DROPEFFECT_COPY;
        return S_OK;
    }

private:
    static FORMATETC FileFormat() { return {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

    HWND m_frame = nullptr;
    ATL::CComPtr<IDropTarget> m_native;
    bool m_files = false;
};

// The ATL host requests the drop target before the first document is loaded.
// Keep the site's defaults and its script extension when installing the target.
class BrowserFileDropHandler :
    public ATL::CComObjectRootEx<ATL::CComSingleThreadModel>,
    public IDocHostUIHandlerDispatch
{
public:
    BEGIN_COM_MAP(BrowserFileDropHandler)
        COM_INTERFACE_ENTRY(IDocHostUIHandlerDispatch)
        COM_INTERFACE_ENTRY(IDispatch)
    END_COM_MAP()

    static HRESULT Create(HWND frame, IDocHostUIHandlerDispatch** target)
    {
        *target = nullptr;
        ATL::CComObject<BrowserFileDropHandler>* result = nullptr;
        const HRESULT hr = ATL::CComObject<BrowserFileDropHandler>::CreateInstance(&result);
        if (FAILED(hr)) return hr;
        result->m_frame = frame;
        result->AddRef();
        *target = result;
        return S_OK;
    }

    void SetExternal(IDispatch* external) { m_external = external; }

    STDMETHOD(GetDropTarget)(IUnknown* native, IUnknown** target) override
    {
        ATL::CComQIPtr<IDropTarget> defaultTarget(native);
        ATL::CComPtr<IDropTarget> wrapper;
        const HRESULT hr = FileDropTarget::Create(m_frame, defaultTarget, &wrapper);
        if (FAILED(hr)) return hr;
        *target = wrapper.Detach();
        return S_OK;
    }

    STDMETHOD(GetExternal)(IDispatch** external) override { return m_external.CopyTo(external); }
    STDMETHOD(GetHostInfo)(DWORD* flags, DWORD* doubleClick) override
    {
        *flags = DOCHOSTUIFLAG_NO3DBORDER;
        *doubleClick = DOCHOSTUIDBLCLK_DEFAULT;
        return S_OK;
    }
    STDMETHOD(ShowContextMenu)(DWORD, DWORD, DWORD, IUnknown*, IDispatch*, HRESULT* result) override
        { *result = S_FALSE; return S_OK; }
    STDMETHOD(ShowUI)(DWORD, IUnknown*, IUnknown*, IUnknown*, IUnknown*, HRESULT* result) override
        { *result = S_OK; return S_OK; }
    STDMETHOD(HideUI)() override { return S_OK; }
    STDMETHOD(UpdateUI)() override { return S_OK; }
    STDMETHOD(EnableModeless)(VARIANT_BOOL) override { return S_OK; }
    STDMETHOD(OnDocWindowActivate)(VARIANT_BOOL) override { return S_OK; }
    STDMETHOD(OnFrameWindowActivate)(VARIANT_BOOL) override { return S_OK; }
    STDMETHOD(ResizeBorder)(long, long, long, long, IUnknown*, VARIANT_BOOL) override { return S_OK; }
    STDMETHOD(TranslateAccelerator)(DWORD_PTR, DWORD, DWORD_PTR, DWORD_PTR, BSTR, DWORD, HRESULT* result) override
        { *result = S_FALSE; return S_OK; }
    STDMETHOD(GetOptionKeyPath)(BSTR* key, DWORD) override { *key = nullptr; return S_FALSE; }
    STDMETHOD(TranslateUrl)(DWORD, BSTR, BSTR* translated) override { *translated = nullptr; return S_FALSE; }
    STDMETHOD(FilterDataObject)(IUnknown*, IUnknown** replacement) override { *replacement = nullptr; return S_FALSE; }
    STDMETHOD(GetTypeInfoCount)(UINT* count) override { *count = 0; return S_OK; }
    STDMETHOD(GetTypeInfo)(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    STDMETHOD(GetIDsOfNames)(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    STDMETHOD(Invoke)(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override { return E_NOTIMPL; }

private:
    ATL::CComPtr<IDispatch> m_external;
    HWND m_frame = nullptr;
};

} // namespace FbeShellDrop
