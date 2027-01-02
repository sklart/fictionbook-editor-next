if (IsFbeTestScenario(L"source-load-failure-probe")) {
  DWORD written=0;
  try {
    wchar_t target[MAX_PATH]={}; if(!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MALFORMED_SOURCE_PATH",target,_countof(target))) CheckError(E_INVALIDARG);
    ShowView(SOURCE);
    auto text=[&](){const sptr_t n=m_source.SendMessage(SCI_GETLENGTH); std::vector<char> bytes(static_cast<size_t>(n)+1);m_source.SendMessage(SCI_GETTEXT,n+1,reinterpret_cast<LPARAM>(bytes.data()));return CStringA(bytes.data());};
    const CStringA before(text()); const FB::Doc* documentBefore=m_doc;
    ::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE",L"source-before-replace");
    const bool loaded=LoadToScintilla(target);
    wchar_t fault[80]={};const bool consumed=!::GetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE",fault,_countof(fault));
    ::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE",nullptr);
    const bool preserved=text()==before && m_doc==documentBefore;
    const char addition[]=" ";m_source.SendMessage(SCI_APPENDTEXT,1,reinterpret_cast<LPARAM>(addition));
    const bool editable=text()!=before;m_source.SendMessage(SCI_UNDO);
    const bool undone=text()==before;
    CStringA report;report.Format("loaded=%d consumed=%d preserved=%d editable=%d undo=%d\n",loaded,consumed,preserved,editable,undone);
    output.Write(report,report.GetLength(),&written);output.Close();::PostQuitMessage(!loaded && consumed && preserved && editable && undone ? 0 : 1);
  } catch(const _com_error& e) {CStringA report;report.Format("error=0x%08lX\n",static_cast<unsigned long>(e.Error()));output.Write(report,report.GetLength(),&written);output.Close();::PostQuitMessage(2);}
  return 0;
}
if (IsFbeTestScenario(L"recovery-source-refusal")) {
  DWORD written=0;
  try {
    ShowView(SOURCE); if (!IsSourceActive()) CheckError(E_FAIL);
    const sptr_t length=m_source.SendMessage(SCI_GETLENGTH); std::vector<char> initial(static_cast<size_t>(length)+1);
    m_source.SendMessage(SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(initial.data()));
    char* found=strstr(initial.data(),"Recovery"); if(!found) CheckError(E_UNEXPECTED);
    const sptr_t start=static_cast<sptr_t>(found-initial.data());
    m_source.SendMessage(SCI_SETSEL,start,start+strlen("Recovery")); m_source.SendMessage(SCI_REPLACESEL,0,reinterpret_cast<LPARAM>("RecoveryEdited"));
    const bool firstSaved=SaveRecoveryNow(); if(!firstSaved) CheckError(E_FAIL);
    wchar_t root[32768]={}; if(!::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT",root,_countof(root))) CheckError(E_INVALIDARG);
    const CString firstPath=CString(root)+L"\\source-first.fb2";
    if(!::CopyFileW(m_recovery.SnapshotPath(),firstPath,TRUE)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    const char invalid[]="<invalid>"; m_source.SendMessage(SCI_APPENDTEXT,sizeof(invalid)-1,reinterpret_cast<LPARAM>(invalid));
    m_source.SendMessage(SCI_BEGINUNDOACTION); const char extra[]="x";m_source.SendMessage(SCI_APPENDTEXT,1,reinterpret_cast<LPARAM>(extra));m_source.SendMessage(SCI_ENDUNDOACTION);m_source.SendMessage(SCI_UNDO);
    auto sourceText=[&](){const sptr_t size=m_source.SendMessage(SCI_GETLENGTH);std::vector<char> text(static_cast<size_t>(size)+1);m_source.SendMessage(SCI_GETTEXT,size+1,reinterpret_cast<LPARAM>(text.data()));return CStringA(text.data());};
    const CStringA before=sourceText(); const bool canUndo=m_source.SendMessage(SCI_CANUNDO)!=0,canRedo=m_source.SendMessage(SCI_CANREDO)!=0;
    const bool secondSaved=SaveRecoveryNow(); const CStringA after=sourceText();
    const bool historySame=canUndo && canRedo && m_source.SendMessage(SCI_CANUNDO)!=0 && m_source.SendMessage(SCI_CANREDO)!=0;
    m_source.SendMessage(SCI_REDO);const CStringA redone=sourceText();m_source.SendMessage(SCI_UNDO);const CStringA undone=sourceText();
    const bool historyExecuted=redone!=before && undone==before;
    CStringA report;report.Format("first-saved=%d second-saved=%d source-same=%d history-same=%d history-executed=%d\n",firstSaved,secondSaved,before==after,historySame,historyExecuted);
    output.Write(report,static_cast<DWORD>(report.GetLength()),&written);output.Close();::PostQuitMessage(firstSaved && !secondSaved && before==after && historySame && historyExecuted ? 0 : 1);
  } catch(const _com_error& error) {CStringA report;report.Format("exception=0x%08lX\n",static_cast<unsigned long>(error.Error()));output.Write(report,report.GetLength(),&written);output.Close();::PostQuitMessage(1);}
  return 0;
}
if (IsFbeTestScenario(L"save-decision-reentrant-close") || IsFbeTestScenario(L"save-decision-reentrant-new") || IsFbeTestScenario(L"save-decision-reentrant-open")) {
  ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
  DWORD written=0;
  try {
    MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document()->parentWindow);
    if (!window) CheckError(E_NOINTERFACE);
    auto execute=[&](const wchar_t* script) { CheckError(window->execScript(_bstr_t(script),_bstr_t(L"JScript"))); };
    execute(L"var n=new ActiveXObject('Msxml2.DOMDocument.6.0');n.loadXML('<data/>');n.documentElement.dataType='bin.base64';n.documentElement.text='CQgHBg==';document.all.binobj.getElementsByTagName('DIV')[0].base64data=n.documentElement.nodeTypedValue;var savedGetBinaries=GetBinaries;GetBinaries=function(d){savedGetBinaries(d);var x=new ActiveXObject('Msxml2.DOMDocument.6.0');x.loadXML('<data/>');x.documentElement.dataType='bin.base64';x.documentElement.text='BQQDAg==';document.all.binobj.getElementsByTagName('DIV')[0].base64data=x.documentElement.nodeTypedValue;GetBinaries=savedGetBinaries;};");
    output.Write("phase=prepared\n",15,&written); const bool dirtyBefore=DocChanged(); FB::Doc* const original=m_doc; const CString path=m_doc->m_filename;
    bool dialogFound=false, answered=false;
    std::thread driver([&]() { HWND dialog=NULL, button=NULL; for(int i=0;i<1000 && !button;++i) { dialog=::FindWindowW(L"FBEThemedMessageDialog",NULL); if(dialog) button=::GetDlgItem(dialog,IDYES); if(!button) ::Sleep(10); } dialogFound=dialog!=NULL && button!=NULL; if(button) answered=::PostMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDYES,BN_CLICKED),reinterpret_cast<LPARAM>(button))!=FALSE; else ::PostThreadMessageW(::GetWindowThreadProcessId(m_hWnd,NULL),WM_QUIT,91,0); });
    bool cancelled=false;
    if (IsFbeTestScenario(L"save-decision-reentrant-new")) { BOOL handled=FALSE; OnFileNew(0,ID_FILE_NEW,NULL,handled); cancelled=m_doc==original; }
    else if (IsFbeTestScenario(L"save-decision-reentrant-open")) { wchar_t target[MAX_PATH]={}; if (!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_DECISION_OPEN_PATH",target,_countof(target))) CheckError(E_INVALIDARG); cancelled=LoadFile(target)==CANCELLED; }
    else { BOOL handled=FALSE; OnClose(WM_CLOSE,0,0,handled); cancelled=::IsWindow(m_hWnd)!=FALSE; }
    driver.join();
    const bool retained=cancelled && m_doc==original && DocChanged();
    FB::Doc::RecoveryBinarySnapshot live; const bool captured=retained && m_doc->CaptureRecoveryBinaries(live);
    wchar_t first[MAX_PATH]={}; const bool copied=::GetEnvironmentVariableW(L"FBE_NEXT_TEST_FIRST_SAVE_PATH",first,_countof(first)) && ::CopyFileW(path,first,FALSE);
    const bool saved=retained && SaveFile(false)==OK && !DocChanged();
    output.Write("phase=saved\n",12,&written); const bool reopened=saved && LoadFile(path)==OK;
    FB::Doc::RecoveryBinarySnapshot reopenedBinary; const bool same=reopened && captured && m_doc->CaptureRecoveryBinaries(reopenedBinary) && FB::Doc::SameRecoveryBinaries(live,reopenedBinary);
    HWND mainWindow=m_hWnd; BOOL handled=FALSE; if(same) OnClose(WM_CLOSE,0,0,handled); const bool closed=same && !::IsWindow(mainWindow);
    CStringA report; report.Format("dirty-before=%d dialog=%d answered=%d cancelled=%d retained=%d copied=%d saved=%d reopened=%d binary-same=%d closed=%d\n",dirtyBefore,dialogFound,answered,cancelled,retained,copied,saved,reopened,same,closed);
    output.Write(report,static_cast<DWORD>(report.GetLength()),&written); output.Close(); ::PostQuitMessage(dirtyBefore && dialogFound && answered && cancelled && retained && copied && saved && reopened && same && closed ? 0 : 1);
  } catch(const _com_error& error) { CStringA report; report.Format("exception=0x%08lX\n",static_cast<unsigned long>(error.Error())); output.Write(report,report.GetLength(),&written); output.Close(); ::PostQuitMessage(1); }
  return 0;
}
if (IsFbeTestScenario(L"binary-dirty-contract")) {
  DWORD written=0;
  try {
    wchar_t caseName[32]={}; if (!::GetEnvironmentVariableW(L"FBE_NEXT_BINARY_DIRTY_CASE", caseName, _countof(caseName))) CheckError(E_INVALIDARG);
    const CString mode(caseName); MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
    MSHTML::IHTMLWindow2Ptr window(document ? document->parentWindow : NULL); if (!window) CheckError(E_NOINTERFACE);
    auto execute = [&](const wchar_t* script) { CheckError(window->execScript(_bstr_t(script), _bstr_t(L"JScript"))); };
    const bool cleanBefore = !DocChanged(); if (!cleanBefore) CheckError(E_UNEXPECTED);
    bool changed=false, cleanAfter=false, saved=false, saveFailed=false;
    if (mode == L"read") {
      execute(L"var dirtyRead=document.all.binobj.getElementsByTagName('DIV')[0].base64data;");
      cleanAfter=!DocChanged();
    } else if (mode == L"validate") {
      int line=0,col=0; const bool valid=m_doc->Validate(line,col); cleanAfter=valid && !DocChanged();
    } else if (mode == L"recovery-clean") {
      const ULONGLONG before=g_recoveryDiagnostics.written; const bool ok=SaveRecoveryNow();
      cleanAfter=ok && g_recoveryDiagnostics.written==before && !DocChanged();
    } else if (mode == L"reentrant-save") {
      execute(L"var savedGetBinaries=GetBinaries;GetBinaries=function(d){savedGetBinaries(d);var n=new ActiveXObject('Msxml2.DOMDocument.6.0');n.loadXML('<data/>');n.documentElement.dataType='bin.base64';n.documentElement.text='CQgHBg==';document.all.binobj.getElementsByTagName('DIV')[0].base64data=n.documentElement.nodeTypedValue;GetBinaries=savedGetBinaries;};");
      saved=m_doc->Save(); changed=DocChanged(); cleanAfter=!changed;
    } else {
      if (mode == L"replace" || mode == L"save-error")
        execute(L"var dirtyData=new ActiveXObject('Msxml2.DOMDocument.6.0');dirtyData.loadXML('<data/>');dirtyData.documentElement.dataType='bin.base64';dirtyData.documentElement.text='CQgHBg==';document.all.binobj.getElementsByTagName('DIV')[0].base64data=dirtyData.documentElement.nodeTypedValue;");
      else if (mode == L"id") execute(L"document.all.binobj.getElementsByTagName('DIV')[0].all.id.value='changed.bin';");
      else if (mode == L"mime") execute(L"document.all.binobj.getElementsByTagName('DIV')[0].all.type.value='image/example';");
      else if (mode == L"delete") execute(L"document.all.binobj.getElementsByTagName('DIV')[0].removeNode(true);");
      else if (mode == L"add") execute(L"var dirtyData=new ActiveXObject('Msxml2.DOMDocument.6.0');dirtyData.loadXML('<data/>');dirtyData.documentElement.dataType='bin.base64';dirtyData.documentElement.text='CQgHBg==';apiAddBinary('', 'added.bin', 'application/octet-stream', dirtyData.documentElement.nodeTypedValue);");
      else CheckError(E_INVALIDARG);
      changed=DocChanged();
      if (mode == L"save-error") {
        const DWORD oldAttrs=::GetFileAttributesW(m_doc->m_filename);
        if (oldAttrs==INVALID_FILE_ATTRIBUTES || !::SetFileAttributesW(m_doc->m_filename,oldAttrs|FILE_ATTRIBUTE_READONLY)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
        saveFailed=!m_doc->Save(); ::SetFileAttributesW(m_doc->m_filename,oldAttrs);
        cleanAfter=!DocChanged();
      } else {
        saved=m_doc->Save(); cleanAfter=saved && !DocChanged();
      }
    }
    const bool readonlyCase=mode==L"read" || mode==L"validate" || mode==L"recovery-clean";
    const bool passed=cleanBefore && (readonlyCase ? cleanAfter : mode==L"reentrant-save" ? saved && changed : changed && (mode==L"save-error" ? saveFailed && !cleanAfter : saved && cleanAfter));
    CStringA report; report.Format("clean-before=%d changed=%d saved=%d save-failed=%d clean-after=%d\n",cleanBefore,changed,saved,saveFailed,cleanAfter);
    output.Write(report,static_cast<DWORD>(report.GetLength()),&written);output.Close();::PostQuitMessage(passed?0:1);
  } catch(const _com_error& error) { CStringA report;report.Format("exception=0x%08lX\n",static_cast<unsigned long>(error.Error()));output.Write(report,report.GetLength(),&written);output.Close();::PostQuitMessage(1); }
  return 0;
}
if (IsFbeTestScenario(L"recovery-redo-links-probe")) {
  DWORD written=0;
  try {
    MSHTML::IHTMLDocument2Ptr doc(m_doc->m_body.Document());
    MSHTML::IHTMLElementPtr body(doc->all->item(L"fbw_body"));
    MSHTML::IHTMLElementPtr section(MSHTML::IHTMLDocument3Ptr(doc)->getElementById(L"target"));
    if(!section) CheckError(E_UNEXPECTED);
    MSHTML::IHTMLElementCollectionPtr paragraphs(MSHTML::IHTMLElement2Ptr(section)->getElementsByTagName(L"P"));
    MSHTML::IHTMLElementPtr target(paragraphs && paragraphs->length ? paragraphs->item(0L) : 0);
    if(!doc || !body || !target) CheckError(E_UNEXPECTED);
    wchar_t titleMode[4] = {};
    if (::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_TITLE_PROBE",titleMode,_countof(titleMode))==1 && titleMode[0]==L'1') {
      ShowView(DESC);
      MSHTML::IHTMLInputElementPtr title(MSHTML::IHTMLDocument3Ptr(doc)->getElementById(L"tiTitle"));
      if (!title) CheckError(E_UNEXPECTED);
      title->value=L"RECOVERY_CHANGED_TITLE"; m_doc->ResetSavePoint();
      const ULONGLONG before=g_recoveryDiagnostics.written; const bool saved=SaveRecoveryNow();
      const bool wrote=g_recoveryDiagnostics.written==before+1;
      CStringA row;row.Format("saved=%d wrote=%d live-title=%d\n",saved,wrote,CString(static_cast<LPCWSTR>(title->value))==L"RECOVERY_CHANGED_TITLE");
      output.Write(row,static_cast<DWORD>(row.GetLength()),&written);output.Close();::PostQuitMessage(saved && wrote ? 0 : 1);return 0;
    }
    wchar_t cleanMode[4] = {};
    if (::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_BINARY_CLEAN",cleanMode,_countof(cleanMode))==1 && cleanMode[0]==L'1') {
      const bool cleanBefore=!DocChanged();
      MSHTML::IHTMLWindow2Ptr window(doc->parentWindow); if (!window) CheckError(E_NOINTERFACE);
      const wchar_t* script=L"var t=new ActiveXObject('Msxml2.DOMDocument.6.0');t.loadXML('<data/>');t.documentElement.dataType='bin.base64';t.documentElement.text='CQgHBg==';var a=document.all.binobj.getElementsByTagName('DIV');for(var i=0;i<a.length;i++){if(a[i].all.id.value=='payload.bin'){a[i].base64data=t.documentElement.nodeTypedValue;break;}}";
      CheckError(window->execScript(_bstr_t(script),_bstr_t(L"JScript")));
      m_recovery_last_edit_tick=0; const ULONGLONG before=g_recoveryDiagnostics.written;
      wchar_t forcedMode[4] = {};
      if (::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_FORCED",forcedMode,_countof(forcedMode))==1 && forcedMode[0]==L'1') { BOOL handled=FALSE; OnQueryEndSession(0,0,0,handled); }
      else if (!finishAutomaticRecovery()) CheckError(E_FAIL);
      const bool writtenNow=g_recoveryDiagnostics.written==before+1;
      CStringA row;row.Format("clean-before=%d binary-written=%d dirty-after=%d\n",cleanBefore,writtenNow,DocChanged());
      output.Write(row,static_cast<DWORD>(row.GetLength()),&written);output.Close();::PostQuitMessage(cleanBefore && writtenNow ? 0 : 1);return 0;
    }
    CComPtr<IOleUndoManager> manager; IServiceProviderPtr services(doc);
    CheckError(services->QueryService(SID_SOleUndoManager,IID_IOleUndoManager,reinterpret_cast<void**>(&manager)));
    auto history=[&](bool redo) {
      CComPtr<IEnumOleUndoUnits> e; CheckError(redo ? manager->EnumRedoable(&e) : manager->EnumUndoable(&e));
      std::vector<CComPtr<IOleUndoUnit>> units;
      for(;;) { CComPtr<IOleUndoUnit> u; HRESULT hr=e->Next(1,&u,nullptr); if(hr==S_FALSE)break;CheckError(hr);units.push_back(u); }
      return units;
    };
    MSHTML::IMarkupServices2Ptr markup(m_doc->m_body.MarkupServices()); if(!markup) CheckError(E_NOINTERFACE);
    for(int i=0;i<3;++i) {
      MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(doc->body)->createTextRange());
      CheckError(range->moveToElementText(target));CheckError(range->collapse(VARIANT_TRUE));
      if(range->move(L"character",1)!=1)CheckError(E_UNEXPECTED);
      m_doc->m_body.SetFocus();CheckError(range->select()); HWND focus=::GetFocus();if(!focus)CheckError(E_FAIL);
      CheckError(markup->raw_BeginUndoUnit(const_cast<wchar_t*>(L"recovery probe edit")));
      ::SendMessageW(focus,WM_CHAR,L'A'+i,0);CheckError(markup->raw_EndUndoUnit());
    }
    BOOL handled=FALSE;m_doc->m_body.OnUndo(0,0,m_doc->m_body,handled);m_doc->m_body.OnUndo(0,0,m_doc->m_body,handled);
    wchar_t binaryMode[4] = {}, noopMode[4] = {};
    const bool binarySecond=::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_BINARY_SECOND",binaryMode,_countof(binaryMode))==1 && binaryMode[0]==L'1';
    const bool binaryNoop=::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_BINARY_NOOP",noopMode,_countof(noopMode))==1 && noopMode[0]==L'1';
    if (binarySecond || binaryNoop) {
      if (!SaveRecoveryNow()) CheckError(E_FAIL);
      MSHTML::IHTMLWindow2Ptr window(doc->parentWindow); if (!window) CheckError(E_NOINTERFACE);
      const wchar_t* script=L"var t=new ActiveXObject('Msxml2.DOMDocument.6.0');t.loadXML('<data/>');t.documentElement.dataType='bin.base64';t.documentElement.text='CQgHBg==';var a=document.all.binobj.getElementsByTagName('DIV');for(var i=0;i<a.length;i++){if(a[i].all.id.value=='payload.bin'){a[i].base64data=t.documentElement.nodeTypedValue;break;}}";
      CString scriptText(script); if (binaryNoop) scriptText.Replace(L"CQgHBg==", L"AAECA/7/");
      CheckError(window->execScript(_bstr_t(scriptText),_bstr_t(L"JScript")));
      m_recovery_last_edit_tick=0;
      const ULONGLONG before=g_recoveryDiagnostics.written;
      if (!finishAutomaticRecovery()) CheckError(E_FAIL);
      const bool secondWritten=g_recoveryDiagnostics.written==before+1;
      CStringA row; row.Format("first-saved=1 second-written=%d\n",secondWritten);
      output.Write(row,static_cast<DWORD>(row.GetLength()),&written); output.Close(); ::PostQuitMessage(secondWritten != binaryNoop ? 0 : 1); return 0;
    }
    wchar_t secondMode[4]={}, writeMode[4]={};
    const bool invalidSecond=::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_SECOND_INVALID",secondMode,_countof(secondMode))==1 && secondMode[0]==L'1';
    const bool writeFailure=::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_WRITE_ERROR",writeMode,_countof(writeMode))==1 && writeMode[0]==L'1';
    if(invalidSecond || writeFailure) {
      if(!SaveRecoveryNow()) CheckError(E_FAIL);
      wchar_t fixtureRoot[32768]={};
      if(!::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT",fixtureRoot,_countof(fixtureRoot))) CheckError(E_INVALIDARG);
      const CString firstPath=CString(fixtureRoot)+L"\\first-recovery.fb2";
      if(!::CopyFileW(m_recovery.SnapshotPath(),firstPath,TRUE)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
      if (invalidSecond) {
        MSHTML::IHTMLElementPtr subtitle(doc->createElement(L"P"));subtitle->className=L"subtitle";
        MSHTML::IHTMLElementPtr strong(doc->createElement(L"STRONG")), nested(doc->createElement(L"P"));nested->innerText=L"Invalid nested paragraph.";
        MSHTML::IHTMLDOMNodePtr(strong)->appendChild(MSHTML::IHTMLDOMNodePtr(nested));
        MSHTML::IHTMLDOMNodePtr(subtitle)->appendChild(MSHTML::IHTMLDOMNodePtr(strong));
        MSHTML::IHTMLDOMNodePtr(section)->appendChild(MSHTML::IHTMLDOMNodePtr(subtitle));
      }
      HANDLE locked = INVALID_HANDLE_VALUE;
      if (writeFailure) {
        locked = ::CreateFileW(m_recovery.SnapshotPath(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (locked == INVALID_HANDLE_VALUE) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
      }
      const CString beforeInvalid(static_cast<const wchar_t*>(body->innerHTML));
      const auto beforeUndo=history(false),beforeRedo=history(true);
      auto writeHtml=[&](const wchar_t* name,const CString& html){CAtlFile file;CheckError(file.Create(CString(fixtureRoot)+L"\\"+name,GENERIC_WRITE,FILE_SHARE_READ,CREATE_NEW));CStringA bytes(CW2A(html,CP_UTF8));CheckError(file.Write(bytes,static_cast<DWORD>(bytes.GetLength())));};
      writeHtml(L"before-invalid.html",beforeInvalid);
      const ULONGLONG countBefore=g_recoveryDiagnostics.written;
      const bool secondSaved=SaveRecoveryNow();
      if (locked != INVALID_HANDLE_VALUE) ::CloseHandle(locked);
      const CString afterInvalid(static_cast<const wchar_t*>(body->innerHTML));writeHtml(L"after-invalid.html",afterInvalid);
      const bool unchanged=beforeInvalid==afterInvalid;
      const auto afterUndo=history(false),afterRedo=history(true);
      m_doc->m_body.SetFocus();
      const HRESULT redoResult=static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_REDO));
      const CString afterRealRedo(static_cast<const wchar_t*>(body->innerHTML));
      const HRESULT undoResult=static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_UNDO));
      const CString afterRealUndo(static_cast<const wchar_t*>(body->innerHTML));
      const bool executed=!beforeRedo.empty() && SUCCEEDED(redoResult) && SUCCEEDED(undoResult) && afterRealRedo!=beforeInvalid && afterRealUndo==beforeInvalid;
      const bool preserved=beforeUndo==afterUndo && beforeRedo==afterRedo;
      CStringA row;row.Format("first-saved=1 second-saved=%d second-written=%d html-same=%d undo-before=%u undo-after=%u redo-before=%u redo-after=%u history-same=%d history-executed=%d\n",secondSaved,g_recoveryDiagnostics.written!=countBefore,unchanged,(unsigned)beforeUndo.size(),(unsigned)afterUndo.size(),(unsigned)beforeRedo.size(),(unsigned)afterRedo.size(),preserved,executed);
      output.Write(row,static_cast<DWORD>(row.GetLength()),&written);output.Close();::PostQuitMessage(!secondSaved && unchanged && preserved && executed ? 0 : 1);return 0;
    }
    const auto undoBefore=history(false),redoBefore=history(true);const CString htmlBefore(static_cast<const wchar_t*>(body->innerHTML));
    const bool dirty=m_doc->DocChanged(); const ULONGLONG writes=g_recoveryDiagnostics.written;
    if(undoBefore.size()!=1 || redoBefore.size()!=2 || !dirty)CheckError(E_UNEXPECTED);
    FB::Doc* const original=m_doc;
    const bool saved=SaveRecoveryNow();const bool wrote=g_recoveryDiagnostics.written==writes+1;
    if (m_doc != original) CheckError(E_UNEXPECTED);
    wchar_t reentered[4] = {}; const bool reentrantObserved = ::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_REENTERED", reentered, _countof(reentered)) == 1 && reentered[0] == L'1';
    if (reentrantObserved) { const char* marker = "reentrant-observed=1\n"; output.Write(marker, static_cast<DWORD>(strlen(marker)), &written); }
    const auto undoAfter=history(false),redoAfter=history(true);const CString htmlAfter(static_cast<const wchar_t*>(body->innerHTML));
    m_doc->m_body.SetFocus();
    const HRESULT redoResult=static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_REDO));
    const CString afterRedo(static_cast<const wchar_t*>(body->innerHTML));
    const HRESULT undoResult=static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_UNDO));
    const CString afterUndo(static_cast<const wchar_t*>(body->innerHTML));
    const bool historyExecuted=SUCCEEDED(redoResult) && SUCCEEDED(undoResult) && afterRedo!=htmlBefore && afterUndo==htmlBefore;
    CStringA row;row.Format("saved=%d wrote=%d html-same=%d undo-before=%u undo-after=%u redo-before=%u redo-after=%u undo-same=%d redo-same=%d dirty-before=%d dirty-after=%d history-executed=%d\n",saved,wrote,htmlBefore==htmlAfter,(unsigned)undoBefore.size(),(unsigned)undoAfter.size(),(unsigned)redoBefore.size(),(unsigned)redoAfter.size(),undoBefore==undoAfter,redoBefore==redoAfter,dirty,m_doc->DocChanged(),historyExecuted);
    output.Write(row,static_cast<DWORD>(row.GetLength()),&written);output.Close();::PostQuitMessage(saved && wrote && htmlBefore==htmlAfter && undoBefore==undoAfter && redoBefore==redoAfter && historyExecuted ? 0 : 1);
  } catch(const _com_error& e) {CStringA row;row.Format("exception=0x%08lX\n",(unsigned long)e.Error());output.Write(row,row.GetLength(),&written);output.Close();::PostQuitMessage(1);}
  return 0;
}
#include "RuntimeTestFileClose.inl"
#include "RuntimeTestNewDocument.inl"
#include "RuntimeTestNbspInput.inl"
#include "RuntimeTestReplaceAll.inl"
if(IsFbeTestScenario(L"issue64-runtime")) return RunIssue64Runtime(output);
	if (IsFbeTestScenario(L"search-history-migrate") || IsFbeTestScenario(L"search-history-migrate-read"))
	{
		const bool migrate = IsFbeTestScenario(L"search-history-migrate");
		struct TestKey {
			CRegKey root; CString path;
			~TestKey() {
				FRBase::HistoryTestRegistryRoot() = NULL;
				root.Close();
				if (!path.IsEmpty()) { ::RegDeleteTreeW(HKEY_CURRENT_USER, path); ::RegDeleteKeyW(HKEY_CURRENT_USER, path); }
			}
		} key;
		bool isolated = !migrate;
		if (migrate && DeploymentContext::CurrentMode() == DeploymentContext::Mode::Installed && !DeploymentContext::TestSettingsDirectory().empty()) {
			GUID id = {}; wchar_t guid[40] = {};
			if (SUCCEEDED(::CoCreateGuid(&id)) && ::StringFromGUID2(id, guid, _countof(guid))) {
				CString candidate; candidate.Format(L"Software\\FBEHistoryTest-%s", guid);
				HKEY root = NULL; DWORD disposition = 0;
				if (::RegCreateKeyExW(HKEY_CURRENT_USER, candidate, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &root, &disposition) == ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY) {
					key.path = candidate;
					key.root.Attach(root);
					auto seed = [&](LPCWSTR name, LPCWSTR first, LPCWSTR second) {
						HKEY handle = NULL;
						if (::RegCreateKeyExW(key.root, name, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &handle, NULL) != ERROR_SUCCESS) return false;
						CRegKey entries; entries.Attach(handle);
						return entries.SetDWORDValue(L"", second ? 2 : 1) == ERROR_SUCCESS && entries.SetStringValue(L"0", first) == ERROR_SUCCESS &&
							(!second || entries.SetStringValue(L"1", second) == ERROR_SUCCESS);
					};
					isolated = seed(L"SearchHistory", L"legacy-search-one", L"legacy-search-two") && seed(L"ReplaceHistory", L"legacy-replace", NULL);
					if (isolated) FRBase::HistoryTestRegistryRoot() = key.root;
				} else if (root) { ::RegCloseKey(root); }
			}
		}
		BOOL handled = FALSE;
		auto openDialog = [this, &handled] {
			m_doc->m_body.OnReplace(0, ID_EDIT_REPLACE, m_doc->m_body, handled);
			const HWND dialog = m_doc->m_body.m_replace_dlg ? m_doc->m_body.m_replace_dlg->m_hWnd : NULL;
			return dialog;
		};
		auto at = [](HWND dialog, int id, LPCWSTR value, int index) {
			return dialog && ::SendMessageW(::GetDlgItem(dialog, id), CB_FINDSTRINGEXACT,
				static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(value)) == index;
		};
		HWND dialog = isolated ? openDialog() : NULL;
		const bool loaded = at(dialog, IDC_TEXT, L"legacy-search-one", 0) && at(dialog, IDC_TEXT, L"legacy-search-two", 1) && at(dialog, IDC_REPLACE, L"legacy-replace", 0);
		if (dialog) ::SendMessageW(dialog, WM_CLOSE, 0, 0);
		const bool saved = ::GetFileAttributesW(U::GetSettingsDir() + L"SearchHistory.dat") != INVALID_FILE_ATTRIBUTES &&
			::GetFileAttributesW(U::GetSettingsDir() + L"ReplaceHistory.dat") != INVALID_FILE_ATTRIBUTES;
		FRBase::HistoryTestRegistryRoot() = NULL;
		dialog = isolated ? openDialog() : NULL;
		const bool reread = at(dialog, IDC_TEXT, L"legacy-search-one", 0) && at(dialog, IDC_TEXT, L"legacy-search-two", 1) && at(dialog, IDC_REPLACE, L"legacy-replace", 0);
		if (dialog) ::SendMessageW(dialog, WM_CLOSE, 0, 0);
		CStringA report; report.Format("isolated=%d\nloaded=%d\nsaved=%d\nreread=%d\n", isolated, loaded, saved, reread);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close();
		::PostQuitMessage(isolated && loaded && saved && reread ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"search-history-readonly"))
	{
		BOOL handled = FALSE;
		auto openDialog = [this, &handled] {
			m_doc->m_body.OnReplace(0, ID_EDIT_REPLACE, m_doc->m_body, handled);
			const HWND dialog = m_doc->m_body.m_replace_dlg ? m_doc->m_body.m_replace_dlg->m_hWnd : NULL;
			return dialog;
		};
		auto contains = [](HWND dialog, LPCWSTR value) {
			return dialog && ::SendMessageW(::GetDlgItem(dialog, IDC_TEXT), CB_FINDSTRINGEXACT,
				static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(value)) != CB_ERR;
		};
		const CString path = U::GetSettingsDir() + L"SearchHistory.dat";
		const DWORD attributes = ::GetFileAttributesW(path);
		const bool readonly = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0;
		HWND dialog = openDialog();
		const bool initial = contains(dialog, L"blank.fb2") && contains(dialog, L"ABSENT_HISTORY_PATTERN_8472");
		if (dialog) {
			::SetWindowTextW(::GetDlgItem(dialog, IDC_TEXT), L"READONLY_NEW_ENTRY_8472");
			::SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
			dialog = openDialog();
		}
		const bool preserved = contains(dialog, L"blank.fb2") && contains(dialog, L"ABSENT_HISTORY_PATTERN_8472") &&
			!contains(dialog, L"READONLY_NEW_ENTRY_8472");
		if (dialog) ::SendMessageW(dialog, WM_CLOSE, 0, 0);
		CStringA report; report.Format("readonly=%d\ninitial=%d\npreserved=%d\n", readonly, initial, preserved);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close();
		::PostQuitMessage(readonly && initial && preserved ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"search-history-find"))
	{
		auto stage = [&](const char* value) { DWORD bytes = 0; output.Write(value, static_cast<DWORD>(strlen(value)), &bytes); output.Flush(); };
		stage("stage=start\n");
		BOOL handled = FALSE;
		ShowView(BODY); m_doc->m_body.SetFocus();
		stage("stage=body\n");
		m_doc->m_body.OnFind(0, ID_EDIT_FIND, m_doc->m_body, handled);
		stage("stage=find-open\n");
		HWND find = m_doc->m_body.m_find_dlg ? m_doc->m_body.m_find_dlg->m_hWnd : NULL;
		static int dismissed = 0; dismissed = 0;
		const UINT_PTR timer = ::SetTimer(NULL, 0, 30, [](HWND, UINT, UINT_PTR, DWORD) {
			::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
				wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
				if ((wcscmp(name, L"#32770") == 0 || wcscmp(name, L"FBEThemedMessageDialog") == 0) && !::GetDlgItem(window, IDC_TEXT)) {
					const int button = ::GetDlgItem(window, IDOK) ? IDOK : ::GetDlgItem(window, IDCANCEL) ? IDCANCEL : 0;
					if (button) { ++dismissed; ::PostMessageW(window, WM_COMMAND, button, 0); }
				}
				return TRUE;
			}, 0);
		});
		bool found = false, missing = false, switched = false;
		if (find && timer) {
			::CheckDlgButton(find, IDC_REGEXP, BST_UNCHECKED);
			::SetWindowTextW(::GetDlgItem(find, IDC_TEXT), L"blank.fb2");
			stage("stage=before-found\n");
			::SendMessageW(find, WM_COMMAND, IDC_FIND_FROM_START, 0);
			stage("stage=after-found\n");
			found = dismissed == 0 && ::SendMessageW(::GetDlgItem(find, IDC_TEXT), CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(L"blank.fb2")) == 0;
			::SetWindowTextW(::GetDlgItem(find, IDC_TEXT), L"ABSENT_HISTORY_PATTERN_8472");
			stage("stage=before-missing\n");
			::SendMessageW(find, WM_COMMAND, IDC_FIND_FROM_START, 0);
			stage("stage=after-missing\n");
			missing = dismissed > 0;
			::SendMessageW(find, WM_CLOSE, 0, 0);
			m_doc->m_body.OnReplace(0, ID_EDIT_REPLACE, m_doc->m_body, handled);
			HWND replace = m_doc->m_body.m_replace_dlg ? m_doc->m_body.m_replace_dlg->m_hWnd : NULL;
			HWND combo = replace ? ::GetDlgItem(replace, IDC_TEXT) : NULL;
			switched = combo && ::SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(L"ABSENT_HISTORY_PATTERN_8472")) == 0 &&
				::SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(L"blank.fb2")) == 1;
			if (replace) ::SendMessageW(replace, WM_CLOSE, 0, 0);
		}
		if (timer) ::KillTimer(NULL, timer);
		CStringA report; report.Format("found=%d\nmissing=%d\nswitched=%d\n", found, missing, switched);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close();
		::PostQuitMessage(found && missing && switched ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"search-history-corrupt"))
	{
		const CString path = U::GetSettingsDir() + L"SearchHistory.dat";
		CAtlFile beforeFile;
		char before[8] = {}; DWORD read = 0;
		const bool beforeOk = SUCCEEDED(beforeFile.Create(path, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING)) &&
			SUCCEEDED(beforeFile.Read(before, sizeof(before), read)) && read == sizeof(before);
		beforeFile.Close();
		BOOL handled = FALSE;
		m_doc->m_body.OnReplace(0, ID_EDIT_REPLACE, m_doc->m_body, handled);
		HWND dialog = m_doc->m_body.m_replace_dlg ? m_doc->m_body.m_replace_dlg->m_hWnd : NULL;
		const bool empty = dialog && ::SendMessageW(::GetDlgItem(dialog, IDC_TEXT), CB_GETCOUNT, 0, 0) == 0;
		if (dialog) {
			::SetWindowTextW(::GetDlgItem(dialog, IDC_TEXT), L"new history entry");
			::SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
		}
		CAtlFile afterFile; char after[8] = {}; read = 0;
		const bool preserved = beforeOk && SUCCEEDED(afterFile.Create(path, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING)) &&
			SUCCEEDED(afterFile.Read(after, sizeof(after), read)) && read == sizeof(after) && memcmp(before, after, sizeof(before)) == 0;
		CStringA report; report.Format("opened=%d\nempty=%d\npreserved=%d\n", dialog != NULL, empty, preserved);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close();
		::PostQuitMessage(dialog && empty && preserved ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"search-history-write") || IsFbeTestScenario(L"search-history-read"))
	{
		const bool write = IsFbeTestScenario(L"search-history-write");
		bool opened = false, first = false, ordered = false, deduplicated = false;
		bool closeButton = !write, escape = !write;
		BOOL handled = FALSE;
		auto openDialog = [this, &handled] {
			m_doc->m_body.OnReplace(0, ID_EDIT_REPLACE, m_doc->m_body, handled);
			const HWND dialog = m_doc->m_body.m_replace_dlg ? m_doc->m_body.m_replace_dlg->m_hWnd : NULL;
			return dialog;
		};
		auto hasEntry = [](HWND dialog, int id, LPCWSTR value, int index) {
			HWND combo = ::GetDlgItem(dialog, id);
			return combo && ::SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(value)) == index;
		};
		HWND dialog = openDialog(); opened = dialog != NULL;
		if (dialog && write)
		{
			::SetWindowTextW(::GetDlgItem(dialog, IDC_TEXT), L"шаблон\\d+");
			::SetWindowTextW(::GetDlgItem(dialog, IDC_REPLACE), L"замена<&>");
			HWND close = ::GetDlgItem(dialog, IDCANCEL);
			if (close) ::SendMessageW(close, BM_CLICK, 0, 0);
			closeButton = close && !::IsWindow(dialog);
			dialog = openDialog();
			first = dialog && hasEntry(dialog, IDC_TEXT, L"шаблон\\d+", 0) && hasEntry(dialog, IDC_REPLACE, L"замена<&>", 0);
			if (dialog) {
				::SetWindowTextW(::GetDlgItem(dialog, IDC_TEXT), L"второй");
				::SendMessageW(dialog, WM_CLOSE, 0, 0);
				dialog = openDialog();
			}
			ordered = dialog && hasEntry(dialog, IDC_TEXT, L"второй", 0) && hasEntry(dialog, IDC_TEXT, L"шаблон\\d+", 1) &&
				hasEntry(dialog, IDC_REPLACE, L"замена<&>", 0);
			if (dialog) {
				::SetWindowTextW(::GetDlgItem(dialog, IDC_TEXT), L"шаблон\\d+");
				::SetWindowTextW(::GetDlgItem(dialog, IDC_REPLACE), L"");
				MSG key = {}; key.hwnd = ::GetDlgItem(dialog, IDC_TEXT); key.message = WM_KEYDOWN; key.wParam = VK_ESCAPE;
				const bool dispatched = ::IsDialogMessageW(dialog, &key) != FALSE;
				escape = dispatched && !::IsWindow(dialog);
				dialog = openDialog();
			}
			deduplicated = dialog && hasEntry(dialog, IDC_TEXT, L"шаблон\\d+", 0) && hasEntry(dialog, IDC_TEXT, L"второй", 1) &&
				::SendMessageW(::GetDlgItem(dialog, IDC_TEXT), CB_GETCOUNT, 0, 0) == 2 &&
				::SendMessageW(::GetDlgItem(dialog, IDC_REPLACE), CB_GETCOUNT, 0, 0) == 1;
		}
		else if (dialog)
		{
			first = hasEntry(dialog, IDC_TEXT, L"шаблон\\d+", 0) && hasEntry(dialog, IDC_TEXT, L"второй", 1);
			ordered = hasEntry(dialog, IDC_REPLACE, L"замена<&>", 0);
			deduplicated = ::SendMessageW(::GetDlgItem(dialog, IDC_TEXT), CB_GETCOUNT, 0, 0) == 2 &&
				::SendMessageW(::GetDlgItem(dialog, IDC_REPLACE), CB_GETCOUNT, 0, 0) == 1;
		}
		if (dialog) ::SendMessageW(dialog, WM_CLOSE, 0, 0);
		CStringA report; report.Format("opened=%d\nfirst=%d\nordered=%d\ndeduplicated=%d\nclose-button=%d\nescape=%d\n", opened, first, ordered, deduplicated, closeButton, escape);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Flush(); output.Close();
		::PostQuitMessage(opened && first && ordered && deduplicated && closeButton && escape ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"script-card-external-runtime"))
	{
		std::vector<wchar_t> path(32768, L'\0');
		const DWORD pathLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_CARD_SCRIPT", path.data(), static_cast<DWORD>(path.size()));
		if(pathLength == 0 || pathLength >= path.size()) { ::PostQuitMessage(2); return 0; }
		ScriptCards::Card card = ScriptCards::LoadFile(path.data());
		std::vector<wchar_t> resources(32768, L'\0');
		const DWORD resourceLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_CARD_RESOURCE_ROOT", resources.data(), static_cast<DWORD>(resources.size()));
		if(resourceLength > 0 && resourceLength < resources.size()) ScriptCards::VerifyDependencies(card, resources.data());
		const CString preview = ScriptCards::ReadPreviewSummary(path.data());
		ScriptDescriptor previewScript = {}; previewScript.path = path.data(); previewScript.uid = L"external-card-probe";
		const CString treePreview = m_document_tree.m_tree.m_tree.ScriptPreviewSummary(previewScript);
		const CString external = ScriptCards::ExternalCardPath(path.data());
		bool previewWithoutScriptRead = false;
		if(!external.IsEmpty() && !treePreview.IsEmpty())
		{
			HANDLE blocked = ::CreateFileW(path.data(), GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if(blocked != INVALID_HANDLE_VALUE)
			{
				previewWithoutScriptRead = ScriptCards::ReadPreviewSummary(path.data()) == treePreview &&
					m_document_tree.m_tree.m_tree.ScriptPreviewSummary(previewScript) == treePreview;
				::CloseHandle(blocked);
			}
		}
		std::vector<wchar_t> replacement(32768, L'\0');
		const DWORD replacementLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_CARD_REPLACEMENT", replacement.data(), static_cast<DWORD>(replacement.size()));
		bool cacheRefreshed = false, cacheRestored = true;
		if(replacementLength > 0 && replacementLength < replacement.size() && !external.IsEmpty())
		{
			WIN32_FILE_ATTRIBUTE_DATA oldInfo = {}, replacementInfo = {};
			const CString backup = external + L".probe-backup";
			const bool sameSize = ::GetFileAttributesExW(external, GetFileExInfoStandard, &oldInfo) &&
				::GetFileAttributesExW(replacement.data(), GetFileExInfoStandard, &replacementInfo) &&
				oldInfo.nFileSizeHigh == replacementInfo.nFileSizeHigh && oldInfo.nFileSizeLow == replacementInfo.nFileSizeLow;
			const bool backedUp = sameSize && ::CopyFileW(external, backup, TRUE);
			if(backedUp && ::CopyFileW(replacement.data(), external, FALSE))
			{
				HANDLE changed = ::CreateFileW(external, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
				const bool timeRestored = changed != INVALID_HANDLE_VALUE && ::SetFileTime(changed, NULL, NULL, &oldInfo.ftLastWriteTime);
				if(changed != INVALID_HANDLE_VALUE) ::CloseHandle(changed);
				const CString nextPreview = m_document_tree.m_tree.m_tree.ScriptPreviewSummary(previewScript);
				cacheRefreshed = timeRestored && nextPreview != treePreview && nextPreview == L"External updated";
			}
			cacheRestored = backedUp && ::CopyFileW(backup, external, FALSE);
			if(backedUp) ::DeleteFileW(backup);
		}
		CStringA report;
		report.Format("state=%d\ndependency-state=%d\ncache-refreshed=%d\ncache-restored=%d\npreview-without-script-read=%d\nsummary=%s\npreview=%s\ntree-preview=%s\nexternal=%s\n", static_cast<int>(card.state),
			static_cast<int>(card.dependencyState),
			cacheRefreshed, cacheRestored, previewWithoutScriptRead,
			static_cast<LPCSTR>(CStringA(CW2A(card.summary, CP_UTF8))),
			static_cast<LPCSTR>(CStringA(CW2A(preview, CP_UTF8))),
			static_cast<LPCSTR>(CStringA(CW2A(treePreview, CP_UTF8))),
			static_cast<LPCSTR>(CStringA(CW2A(external, CP_UTF8))));
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(0); return 0;
	}
	if (IsFbeTestScenario(L"script-card-block-runtime"))
	{
		const BYTE ascii[] = "\xEF\xBB\xBF/*<FBE-SCRIPT-CARD version=\"1\">\r\n{}\r\n</FBE-SCRIPT-CARD>*/\r\nABC";
		ScriptCardBlock::Span span;
		const bool asciiSpan = ScriptCardBlock::Find(ascii, sizeof(ascii) - 1, span) == ScriptCardBlock::Status::Present &&
			span.begin == 3 && span.end < sizeof(ascii) - 1;
		const bool asciiHash = ScriptCardBlock::Sha256WithoutCard(ascii, sizeof(ascii) - 1) ==
			L"850e8455109dc0670eaecf5b638e036046b87d83db5d0bbc6b455a027d5a627a";
		const BYTE plain[] = { 'A', 'B', 'C' };
		const bool plainHash = ScriptCardBlock::Sha256WithoutCard(plain, sizeof(plain)) ==
			L"b5d4045c3f466fa91fe2cc6abe79232a1a57cdf104f7a26e716e0a1e2789df78";
		std::vector<BYTE> utf16 = { 0xFF, 0xFE };
		const wchar_t text[] = L"/*<FBE-NEXT-CARD version=\"1\">\n{}\n</FBE-NEXT-CARD>*/\nABC";
		const BYTE* encoded = reinterpret_cast<const BYTE*>(text);
		utf16.insert(utf16.end(), encoded, encoded + (wcslen(text) * sizeof(wchar_t)));
		const bool utf16Hash = ScriptCardBlock::Find(utf16.data(), utf16.size(), span) == ScriptCardBlock::Status::Present &&
			ScriptCardBlock::Sha256WithoutCard(utf16.data(), utf16.size()) ==
			L"c85e33093b36131b8fee0a7df1b83e94e21e78576831e2df7e5965f1c764f748";
		const BYTE invalid[] = "/*<FBE-NEXT-CARD version=\"1\">\n{}";
		const bool malformed = ScriptCardBlock::Find(invalid, sizeof(invalid) - 1, span) == ScriptCardBlock::Status::Malformed;
		const BYTE misplaced[] = "// header\n/*<FBE-NEXT-CARD version=\"1\">\n{}\n</FBE-NEXT-CARD>*/\nABC";
		const bool rejectedMisplaced = ScriptCardBlock::Find(misplaced, sizeof(misplaced) - 1, span) == ScriptCardBlock::Status::Malformed;
		const BYTE duplicate[] = "/*<FBE-SCRIPT-CARD version=\"1\">\n{}\n</FBE-SCRIPT-CARD>*/\n/*<FBE-NEXT-CARD version=\"1\">\n{}\n</FBE-NEXT-CARD>*/\nABC";
		const bool rejectedDuplicate = ScriptCardBlock::Find(duplicate, sizeof(duplicate) - 1, span) == ScriptCardBlock::Status::Malformed;
		const char json[] = "{\"schema\":1,\"title\":\"Example\",\"version\":\"1\",\"authors\":[{\"name\":\"Author\",\"role\":\"author\"}],"
			"\"summary\":\"Summary\",\"description\":\"Description\",\"scope\":\"document\",\"modifiesDocument\":null,"
			"\"requiresSelection\":false,\"usage\":[\"Open\"],\"warnings\":[],\"dependencies\":[],"
			"\"sourceRevision\":{\"algorithm\":\"sha256-exclude-fbe-card-v1\",\"sha256\":\"b5d4045c3f466fa91fe2cc6abe79232a1a57cdf104f7a26e716e0a1e2789df78\",\"reviewStatus\":\"generated\"}}";
		CStringA cardText("/*<FBE-SCRIPT-CARD version=\"1\">\n");
		cardText += json; cardText += "\n</FBE-SCRIPT-CARD>*/\nABC";
		auto parseText = [](const CStringA& value) {
			return ScriptCards::Parse(reinterpret_cast<const BYTE*>(static_cast<LPCSTR>(value)), static_cast<size_t>(value.GetLength()));
		};
		const ScriptCards::Card current = parseText(cardText);
		const bool parsedCurrent = current.state == ScriptCards::State::Current && current.title == L"Example" &&
			current.authors.size() == 1 && current.authors[0].name == L"Author" && current.modifiesDocument == -1;
		const ScriptCards::Card changed = parseText(cardText + " ");
		const bool parsedChanged = changed.state == ScriptCards::State::Changed;
		CStringA uncheckedText(cardText);
		uncheckedText.Replace("\"b5d4045c3f466fa91fe2cc6abe79232a1a57cdf104f7a26e716e0a1e2789df78\"", "null");
		const ScriptCards::Card unchecked = parseText(uncheckedText);
		const bool parsedUnchecked = unchecked.state == ScriptCards::State::Unchecked && !unchecked.currentSha256.IsEmpty();
		CStringA broken(cardText); broken.Replace("\"schema\":1", "\"schema\":2");
		const bool parsedInvalid = parseText(broken).state == ScriptCards::State::Invalid;
		const bool parsedMissing = parseText(CStringA("ABC")).state == ScriptCards::State::Missing;
		CStringA withDependency(cardText);
		withDependency.Replace("\"dependencies\":[]", "\"dependencies\":[{\"path\":\"HTML/helper.html\",\"sha256\":null,\"optional\":false}],\"dependenciesComplete\":false");
		const ScriptCards::Card dependency = parseText(withDependency);
		const bool parsedDependency = dependency.state == ScriptCards::State::Current && dependency.dependencies.size() == 1 &&
			dependency.dependencies[0].path == L"HTML/helper.html" && !dependency.dependencies[0].optional && !dependency.dependenciesComplete;
		CStringA escapingDependency(withDependency);
		escapingDependency.Replace("HTML/helper.html", "../outside.html");
		const bool rejectedDependency = parseText(escapingDependency).state == ScriptCards::State::Invalid;
		CString dependencyRoot(AU::_ARGS.source_memory_benchmark_path);
		const int lastSlash = dependencyRoot.ReverseFind(L'\\');
		dependencyRoot = lastSlash >= 0 ? dependencyRoot.Left(lastSlash) : CString();
		const CString dependencyPath = dependencyRoot + L"\\script-card-dependency.bin";
		CAtlFile dependencyFile;
		const bool openedDependency = !dependencyRoot.IsEmpty() &&
			SUCCEEDED(dependencyFile.Create(dependencyPath, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS));
		DWORD dependencyWritten = 0;
		const bool wroteDependency = openedDependency && SUCCEEDED(dependencyFile.Write("old", 3, &dependencyWritten)) && dependencyWritten == 3;
		dependencyFile.Close();
		CStringA checkedDependency(cardText);
		checkedDependency.Replace("\"dependencies\":[]",
			"\"dependencies\":[{\"path\":\"script-card-dependency.bin\",\"sha256\":\"cba06b5736faf67e54b07b561eae94395e774c517a7d910a54369e1263ccfbd4\",\"optional\":false}],\"dependenciesComplete\":true");
		ScriptCards::Card checked = parseText(checkedDependency);
		if(wroteDependency) ScriptCards::VerifyDependencies(checked, dependencyRoot);
		const bool dependencyCurrent = checked.dependencyState == ScriptCards::Card::DependenciesState::Current &&
			checked.dependencies.size() == 1 && checked.dependencies[0].state == ScriptCards::Dependency::State::Current;
		::DeleteFileW(dependencyPath);
		ScriptCards::VerifyDependencies(checked, dependencyRoot);
		const bool dependencyMissing = checked.dependencyState == ScriptCards::Card::DependenciesState::Changed &&
			checked.dependencies[0].state == ScriptCards::Dependency::State::Missing;
		const bool passed = asciiSpan && asciiHash && plainHash && utf16Hash && malformed && rejectedMisplaced && rejectedDuplicate &&
			parsedCurrent && parsedChanged && parsedUnchecked && parsedInvalid && parsedMissing && parsedDependency && rejectedDependency &&
			dependencyCurrent && dependencyMissing;
		CStringA report; report.Format("ascii-span=%d\nascii-hash=%d\nplain-hash=%d\nutf16-hash=%d\nmalformed=%d\nrejected-misplaced=%d\nrejected-duplicate=%d\nparsed-current=%d\nparsed-changed=%d\nparsed-unchecked=%d\nparsed-invalid=%d\nparsed-missing=%d\nparsed-dependency=%d\nrejected-dependency=%d\ndependency-current=%d\ndependency-missing=%d\nresult=%s\n",
			asciiSpan, asciiHash, plainHash, utf16Hash, malformed, rejectedMisplaced, rejectedDuplicate, parsedCurrent, parsedChanged,
			parsedUnchecked, parsedInvalid, parsedMissing, parsedDependency, rejectedDependency,
			dependencyCurrent, dependencyMissing, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"xml-source-theme-v1-runtime"))
	{
		static const wchar_t* const tokenNames[XML_SRC_STYLE_TOKEN_COUNT] = {
			L"editor.background", L"editor.foreground", L"editor.selection.background", L"editor.selection.foreground",
			L"editor.currentLine.background", L"editor.caret", L"editor.lineNumber", L"editor.lineNumber.active",
			L"editor.matchingTag.background", L"editor.matchingTag.border", L"xml.text", L"xml.tag.name",
			L"xml.tag.delimiter", L"xml.attribute.name", L"xml.attribute.value", L"xml.namespace", L"xml.comment",
			L"xml.entity", L"xml.cdata", L"xml.processingInstruction", L"xml.doctype", L"xml.error", L"xml.warning"
		};
		auto isOptional = [](int token) -> bool
		{
			return token == XML_SRC_STYLE_LINE_NUMBER_ACTIVE || token == XML_SRC_STYLE_MATCHING_TAG_BACKGROUND ||
				token == XML_SRC_STYLE_MATCHING_TAG_BORDER || token == XML_SRC_STYLE_XML_NAMESPACE ||
				token == XML_SRC_STYLE_XML_COMMENT || token == XML_SRC_STYLE_XML_WARNING;
		};
		auto makeTheme = [&](bool omitOptional, const wchar_t* omittedToken, const wchar_t* overriddenToken, const wchar_t* overriddenValue) -> CString
		{
			CString json(L"{\n  \"format\": \"FictionBookEditorNext.CodeTheme\",\n  \"formatVersion\": 1,\n  \"id\": \"xml-theme-v1-test\",\n  \"name\": \"Тема XML\",\n  \"isDark\": false,\n  \"baseThemeId\": \"fbe-light\",\n  \"author\": \"Тест\",\n  \"colors\": {\n");
			bool first = true;
			for (int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token)
			{
				if ((omitOptional && isOptional(token)) || (omittedToken != NULL && wcscmp(tokenNames[token], omittedToken) == 0)) continue;
				if (!first) json += L",\n";
				first = false;
				const bool overridden = overriddenToken != NULL && wcscmp(tokenNames[token], overriddenToken) == 0;
				CString color;
				color.Format(L"\"#%02X%02X%02X\"", 0x10 + token, 0x40 + token, 0x80 + token);
				json.AppendFormat(L"    \"%s\": %s", tokenNames[token], overridden ? overriddenValue : static_cast<LPCWSTR>(color));
			}
			json += L"\n  }\n}\n";
			return json;
		};
		auto writeUtf8 = [](const CString& path, const CString& text) -> bool
		{
			const int byteCount = ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), NULL, 0, NULL, NULL);
			if (byteCount <= 0) return false;
			std::vector<char> bytes(static_cast<size_t>(byteCount));
			if (::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), bytes.data(), byteCount, NULL, NULL) != byteCount) return false;
			HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if (file == INVALID_HANDLE_VALUE) return false;
			DWORD written = 0;
			const bool saved = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, NULL) != FALSE && written == bytes.size();
			::CloseHandle(file);
			return saved;
		};
		auto readStrictUtf8 = [](const CString& path, CString& text) -> bool
		{
			HANDLE file = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if (file == INVALID_HANDLE_VALUE) return false;
			LARGE_INTEGER size = {};
			const bool validSize = ::GetFileSizeEx(file, &size) != FALSE && size.QuadPart > 0 && size.QuadPart <= INT_MAX;
			std::vector<char> bytes(validSize ? static_cast<size_t>(size.QuadPart) : 0);
			DWORD read = 0;
			const bool loaded = validSize && ::ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, NULL) != FALSE && read == bytes.size();
			::CloseHandle(file);
			if (!loaded) return false;
			const int length = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), NULL, 0);
			if (length <= 0) return false;
			wchar_t* const buffer = text.GetBuffer(length);
			const int decoded = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), buffer, length);
			text.ReleaseBuffer(decoded > 0 ? decoded : 0);
			return decoded == length;
		};
		const CString sourcePath = AU::_ARGS.source_memory_benchmark_path + L".source.fbetheme";
		const CString exportedPath = AU::_ARGS.source_memory_benchmark_path + L".exported.fbetheme";
		CString error;
		XmlSourceThemeImport imported = {};
		const bool sourceWritten = writeUtf8(sourcePath, makeTheme(true, NULL, NULL, NULL));
		const bool importedMinimal = sourceWritten && XmlSourceThemes::LoadImportTheme(sourcePath, imported, error);
		const bool fallbacks = importedMinimal &&
			imported.colors[XML_SRC_STYLE_LINE_NUMBER_ACTIVE] == imported.colors[XML_SRC_STYLE_LINE_NUMBER] &&
			imported.colors[XML_SRC_STYLE_MATCHING_TAG_BACKGROUND] == imported.colors[XML_SRC_STYLE_SELECTION_BACKGROUND] &&
			imported.colors[XML_SRC_STYLE_MATCHING_TAG_BORDER] == imported.colors[XML_SRC_STYLE_XML_TAG_NAME] &&
			imported.colors[XML_SRC_STYLE_XML_NAMESPACE] == imported.colors[XML_SRC_STYLE_XML_ATTRIBUTE_NAME] &&
			imported.colors[XML_SRC_STYLE_XML_COMMENT] == imported.colors[XML_SRC_STYLE_XML_TEXT] &&
			imported.colors[XML_SRC_STYLE_XML_WARNING] == imported.colors[XML_SRC_STYLE_XML_ERROR];
		const wchar_t* const optionalTokens[] = {
			L"editor.lineNumber.active", L"editor.matchingTag.background", L"editor.matchingTag.border",
			L"xml.namespace", L"xml.comment", L"xml.warning"
		};
		bool optionalRolesAccepted = true;
		for (size_t index = 0; index < _countof(optionalTokens); ++index)
		{
			XmlSourceThemeImport optionalImport = {};
			optionalRolesAccepted = optionalRolesAccepted && writeUtf8(sourcePath, makeTheme(false, optionalTokens[index], NULL, NULL)) &&
				XmlSourceThemes::LoadImportTheme(sourcePath, optionalImport, error);
		}
		const bool exported = importedMinimal && XmlSourceThemes::ExportThemeFile(imported.info.id, imported.info.name, imported.colors, exportedPath, error, &imported.metadata);
		CString exportedText;
		const bool utf8Export = exported && readStrictUtf8(exportedPath, exportedText) &&
			exportedText.Find(L"\"Тема XML\"") >= 0 && exportedText.Find(L"\"Тест\"") >= 0;
		XmlSourceThemeImport roundTrip = {};
		const bool reimported = utf8Export && XmlSourceThemes::LoadImportTheme(exportedPath, roundTrip, error);
		bool palettePreserved = reimported;
		for (int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT && palettePreserved; ++token)
			palettePreserved = imported.colors[token] == roundTrip.colors[token];
		const bool metadataPreserved = reimported && roundTrip.metadata.baseThemeId == L"fbe-light" && roundTrip.metadata.author == L"Тест";
		const wchar_t* const invalidTokens[] = { L"xml.tag.name", L"editor.background" };
		bool missingRequiredRejected = true;
		for (size_t index = 0; index < _countof(invalidTokens); ++index)
		{
			XmlSourceThemeImport rejected = {};
			missingRequiredRejected = missingRequiredRejected && writeUtf8(sourcePath, makeTheme(false, invalidTokens[index], NULL, NULL)) && !XmlSourceThemes::LoadImportTheme(sourcePath, rejected, error);
		}
		const wchar_t* const invalidValues[] = { L"\"#FFF\"", L"\"red\"", L"\"\"", L"123" };
		bool invalidValuesRejected = true;
		for (size_t index = 0; index < _countof(invalidValues); ++index)
		{
			XmlSourceThemeImport rejected = {};
			invalidValuesRejected = invalidValuesRejected && writeUtf8(sourcePath, makeTheme(false, NULL, L"xml.tag.name", invalidValues[index])) && !XmlSourceThemes::LoadImportTheme(sourcePath, rejected, error);
		}
		CString stagedId;
		XmlSourceThemes::BeginSettingsEdit();
		bool themeTransaction = importedMinimal && XmlSourceThemes::ImportThemeFile(imported, stagedId, error) && XmlSourceThemes::IsUserTheme(stagedId);
		XmlSourceThemes::EndSettingsEdit();
		themeTransaction = themeTransaction && !XmlSourceThemes::IsUserTheme(stagedId);
		XmlSourceThemes::BeginSettingsEdit();
		themeTransaction = themeTransaction && XmlSourceThemes::ImportThemeFile(imported, stagedId, error);
		{ SettingsFileTransaction files; themeTransaction = themeTransaction && XmlSourceThemes::PrepareSettingsEdit(files, error) && files.Commit(); }
		XmlSourceThemes::EndSettingsEdit();
		themeTransaction = themeTransaction && XmlSourceThemes::IsUserTheme(stagedId);
		XmlSourceThemes::BeginSettingsEdit();
		themeTransaction = themeTransaction && XmlSourceThemes::DeleteUserTheme(stagedId, error) && !XmlSourceThemes::IsUserTheme(stagedId);
		XmlSourceThemes::EndSettingsEdit();
		themeTransaction = themeTransaction && XmlSourceThemes::IsUserTheme(stagedId);
		XmlSourceThemes::BeginSettingsEdit();
		themeTransaction = themeTransaction && XmlSourceThemes::DeleteUserTheme(stagedId, error);
		{ SettingsFileTransaction files; themeTransaction = themeTransaction && XmlSourceThemes::PrepareSettingsEdit(files, error) && files.Commit(); }
		XmlSourceThemes::EndSettingsEdit();
		themeTransaction = themeTransaction && !XmlSourceThemes::IsUserTheme(stagedId);
		const bool noSelfReference = reimported && roundTrip.metadata.baseThemeId.CompareNoCase(roundTrip.info.id) != 0;
		HIGHCONTRAST highContrast = {};
		highContrast.cbSize = sizeof(highContrast);
		const bool highContrastEnabled = ::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(highContrast), &highContrast, 0) && (highContrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
		const CString originalTheme = _Settings.GetXmlSrcThemeId();
		auto applyThemeAndReadIndicators = [&](const wchar_t* id, COLORREF& background, COLORREF& border, COLORREF& errorColor, COLORREF& warning) -> bool
		{
			_Settings.SetXmlSrcThemeId(id, false);
			ApplyXmlSourceEditorChanges(false);
			background = static_cast<COLORREF>(m_source.Send(SCI_INDICGETFORE, EDITOR_INDICATOR_TAG_MATCH_BACKGROUND));
			border = static_cast<COLORREF>(m_source.Send(SCI_INDICGETFORE, EDITOR_INDICATOR_TAG_MATCH));
			errorColor = static_cast<COLORREF>(m_source.Send(SCI_INDICGETFORE, EDITOR_INDICATOR_XML_TAG_MISMATCHED));
			warning = static_cast<COLORREF>(m_source.Send(SCI_INDICGETFORE, EDITOR_INDICATOR_XML_TAG_MISSING_OPENING));
			DWORD expectedBackground = 0, expectedBorder = 0;
			const bool expectedColors = highContrastEnabled ||
				(XmlSourceThemes::GetThemeColor(id, XML_SRC_STYLE_MATCHING_TAG_BACKGROUND, expectedBackground) &&
				 XmlSourceThemes::GetThemeColor(id, XML_SRC_STYLE_MATCHING_TAG_BORDER, expectedBorder));
			if (highContrastEnabled) { expectedBackground = ::GetSysColor(COLOR_HIGHLIGHT); expectedBorder = ::GetSysColor(COLOR_HIGHLIGHTTEXT); }
			return expectedColors && background == expectedBackground && border == expectedBorder &&
				m_source.Send(SCI_INDICGETSTYLE, EDITOR_INDICATOR_TAG_MATCH_BACKGROUND) == INDIC_FULLBOX &&
				m_source.Send(SCI_INDICGETALPHA, EDITOR_INDICATOR_TAG_MATCH_BACKGROUND) == 72 &&
				m_source.Send(SCI_INDICGETUNDER, EDITOR_INDICATOR_TAG_MATCH_BACKGROUND) != 0 &&
				m_source.Send(SCI_INDICGETSTYLE, EDITOR_INDICATOR_TAG_MATCH) == INDIC_ROUNDBOX &&
				m_source.Send(SCI_INDICGETALPHA, EDITOR_INDICATOR_TAG_MATCH) == 0 &&
				m_source.Send(SCI_INDICGETOUTLINEALPHA, EDITOR_INDICATOR_TAG_MATCH) == 255 &&
				m_source.Send(SCI_INDICGETUNDER, EDITOR_INDICATOR_TAG_MATCH) == 0;
		};
		COLORREF lightBackground = 0, lightBorder = 0, lightError = 0, lightWarning = 0;
		COLORREF darkBackground = 0, darkBorder = 0, darkError = 0, darkWarning = 0;
		const bool lightApplied = applyThemeAndReadIndicators(L"fbe-light", lightBackground, lightBorder, lightError, lightWarning);
		const bool darkApplied = applyThemeAndReadIndicators(L"fbe-dark", darkBackground, darkBorder, darkError, darkWarning);
		const bool themeSwitchApplied = lightApplied && darkApplied && (highContrastEnabled ||
			(lightBackground != darkBackground && lightBorder != darkBorder && lightError != darkError && lightWarning != darkWarning));
		const bool highContrastSystemColors = !highContrastEnabled ||
			(darkBackground == ::GetSysColor(COLOR_HIGHLIGHT) && darkBorder == ::GetSysColor(COLOR_HIGHLIGHTTEXT) &&
			darkError == ::GetSysColor(COLOR_HOTLIGHT) && darkWarning == ::GetSysColor(COLOR_HOTLIGHT));
		_Settings.SetXmlSrcThemeId(originalTheme, false);
		ApplyXmlSourceEditorChanges(false);
		const bool passed = themeTransaction && importedMinimal && fallbacks && optionalRolesAccepted && exported && utf8Export && reimported && palettePreserved && metadataPreserved && missingRequiredRejected && invalidValuesRejected && noSelfReference && themeSwitchApplied && highContrastSystemColors;
		CStringA report;
		report.Format("import=%d\nfallbacks=%d\noptional_roles=%d\nexport=%d\nutf8_export=%d\nreimport=%d\npalette=%d\nmetadata=%d\nmissing_required=%d\ninvalid_values=%d\nno_self_reference=%d\ntheme_switch=%d\nhigh_contrast_system_colors=%d\nresult=%s\n",
			importedMinimal, fallbacks, optionalRolesAccepted, exported, utf8Export, reimported, palettePreserved, metadataPreserved, missingRequiredRejected, invalidValuesRejected, noSelfReference, themeSwitchApplied, highContrastSystemColors, passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::DeleteFileW(sourcePath); ::DeleteFileW(exportedPath);
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"archive-open-runtime"))
	{
		const bool archiveSource = m_document_session.Location().IsArchive();
		const bool fb2 = m_doc->GetDocumentFileType() == FictionBookFileType::Fb2;
		const bool fbd = m_doc->GetDocumentFileType() == FictionBookFileType::Fbd;
		const bool htmlReady = m_doc->m_body.Document() != NULL;
		const bool rar = m_document_session.Location().containerKind == DocumentContainerKind::Rar;
		// Runtime reports are consumed as UTF-8 by the PowerShell regressions.
		// Do not let the runner's ANSI code page convert a Unicode ZIP entry:
		// on an English Windows image that conversion can throw before the
		// archive-open diagnostic is written.
		const CStringA entryUtf8(CW2A(m_document_session.Location().entryPath, CP_UTF8));
		CStringA report;
		report.Format("archive=%d\nfb2=%d\nfbd=%d\nmshtml=%d\nrar=%d\nentry=%s\n", archiveSource, fb2, fbd, htmlReady, rar,
			static_cast<LPCSTR>(entryUtf8));
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(archiveSource && (fb2 || fbd) && htmlReady ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"archive-runtime") || IsFbeTestScenario(L"archive-rar-save-runtime"))
	{
		const bool archiveSource = m_document_session.Location().IsArchive();
		const bool fb2 = m_doc->GetDocumentFileType() == FictionBookFileType::Fb2;
		const bool htmlReady = m_doc->m_body.Document() != NULL;
		ShowView(SOURCE);
		const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
		const char* markerText = "ARCHIVE_RUNTIME_BEFORE";
		char* marker = strstr(source.data(), markerText);
		if (!marker)
		{
			// The checked-in RAR5 fixture is an existing valid FB2 regression
			// document.  Its stable author field is the edit target for Save As.
			markerText = "FBE Test";
			marker = strstr(source.data(), markerText);
		}
		const bool markerFound = marker != NULL;
		if (markerFound) { const size_t offset = static_cast<size_t>(marker - source.data()); m_source.SendMessage(SCI_SETSEL, offset, offset + strlen(markerText)); m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("ARCHIVE_RUNTIME_AFTER")); }
		int sourceLine = 0, sourceColumn = 0;
		const bool sourceCommitted = markerFound && m_doc->SetXMLAndValidate(m_source, false, sourceLine, sourceColumn);
		ShowView(BODY);
		const bool bodyActive = !IsSourceActive();
		const bool readOnlyArchive = m_document_session.Location().containerKind == DocumentContainerKind::Rar;
		const bool saveAs = IsFbeTestScenario(L"archive-rar-save-runtime");
		const bool shouldSave = !readOnlyArchive || saveAs;
		const bool saved = sourceCommitted && bodyActive && markerFound && (!shouldSave || SaveFile(false) == OK);
		CStringA report;
		report.Format("archive=%d\nfb2=%d\nfbd=%d\nmshtml=%d\nrar=%d\nsave_as=%d\nsource_committed=%d\nbody_active=%d\nentry=%S\nsaved=%d\n", archiveSource, fb2,
			m_doc->GetDocumentFileType() == FictionBookFileType::Fbd, htmlReady, readOnlyArchive, saveAs,
			sourceCommitted, bodyActive, static_cast<LPCWSTR>(m_document_session.Location().entryPath), saved);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(saved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"phase-b-cache-runtime"))
	{
		if (!StartupTrace::Enabled() || !m_doc || !m_doc->m_body.Document())
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		// Validate twice in the same apartment.  The first pass may legitimately
		// use a schema loaded earlier in this lifecycle; only the second pass is
		// required not to add another schema load.
		ShowView(SOURCE);
		int line = 0, column = 0;
		const bool firstValidation = m_doc->SetXMLAndValidate(m_source, true, line, column);
		const ULONGLONG schemasAfterFirst = StartupTrace::XsdSchemaLoadCount();
		const bool secondValidation = m_doc->SetXMLAndValidate(m_source, true, line, column);
		const ULONGLONG schemasAfterSecond = StartupTrace::XsdSchemaLoadCount();

		const ULONGLONG serializationsBefore = StartupTrace::SourceSerializationCount();
		ShowView(BODY); ShowView(SOURCE);
		const ULONGLONG serializationsAfterFirst = StartupTrace::SourceSerializationCount();
		ShowView(BODY); ShowView(SOURCE);
		const ULONGLONG serializationsAfterSecond = StartupTrace::SourceSerializationCount();

		ShowView(BODY);
		MSHTML::IHTMLBodyElementPtr body(m_doc->m_body.Document()->body);
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr paragraph(paragraphs && paragraphs->length ? MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr());
		bool edited = false;
		if (paragraph)
		{
			CString text(static_cast<LPCWSTR>(_bstr_t(paragraph->innerText)));
			text += L" phase-b-cache-edit";
			paragraph->innerText = _bstr_t(static_cast<LPCWSTR>(text));
			BOOL handled = FALSE;
			OnEdChange(0, 0, NULL, handled);
			edited = true;
		}
		// Recovery can advance its own checkpoint independently of the Source
		// projection. A clean recovery checkpoint must not authorize stale XML.
		if (edited) m_doc->MarkDocCP();
		const bool independentCheckpoint = edited && !m_doc->DocRelChanged();
		ShowView(SOURCE);
		const ULONGLONG serializationsAfterEdit = StartupTrace::SourceSerializationCount();
		const bool xsdSecondUnchanged = schemasAfterSecond == schemasAfterFirst;
		const bool sourceSecondUnchanged = serializationsAfterSecond == serializationsAfterFirst;
		const bool sourceInvalidatedAfterEdit = independentCheckpoint && serializationsAfterEdit > serializationsAfterSecond &&
			FbeScripts::SourceBytes(m_source).find("phase-b-cache-edit") != std::string::npos;
		CStringA report;
		report.Format("first_validation=%d\nxsd_after_first=%I64u\nsecond_validation=%d\nxsd_after_second=%I64u\nxsd_second_equals_first=%d\nsource_before=%I64u\nsource_after_first=%I64u\nsource_after_second=%I64u\nunchanged_second_source=%d\nsource_after_edit=%I64u\nedit_invalidates_source=%d\n",
			firstValidation, schemasAfterFirst, secondValidation, schemasAfterSecond, xsdSecondUnchanged,
			serializationsBefore, serializationsAfterFirst, serializationsAfterSecond, sourceSecondUnchanged,
			serializationsAfterEdit, sourceInvalidatedAfterEdit);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(firstValidation && secondValidation && xsdSecondUnchanged && sourceSecondUnchanged && sourceInvalidatedAfterEdit && written == static_cast<DWORD>(report.GetLength()) ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"empty-image-placeholder-runtime"))
	{
		auto bodyPlaceholderState = [&]()
		{
			MSHTML::IHTMLDocument2Ptr document(m_doc ? m_doc->m_body.Document() : NULL);
			MSHTML::IHTMLBodyElementPtr body(document ? document->body : NULL);
			MSHTML::IHTMLElementPtr bodyElement(body);
			const CString html(bodyElement ? static_cast<LPCWSTR>(_bstr_t(bodyElement->innerHTML)) : L"");
			return html.Find(L"href=\"#undefined\"") >= 0 &&
				html.Find(L"fbw-internal:#undefined") >= 0 &&
				html.Find(L"fbw-internal:#\"") < 0;
		};
		ShowView(BODY);
		const bool bodyOpened = bodyPlaceholderState();
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		const bool sourcePreserved = strstr(source.data(), "#undefined") != NULL && strstr(source.data(), "fbw-internal:#") == NULL;
		ShowView(BODY);
		const bool bodyAfterSource = bodyPlaceholderState();
		const CString filename(m_doc->m_filename);
		const bool saved = !filename.IsEmpty() && m_doc->Save();
		const bool reopened = saved && LoadFile(filename) == OK;
		const bool bodyAfterReopen = reopened && bodyPlaceholderState();
		CStringA report;
		report.Format("body_open=%d\nsource=%d\nbody_after_source=%d\nsaved=%d\nreopened=%d\nbody_after_reopen=%d\n",
			bodyOpened, sourcePreserved, bodyAfterSource, saved, reopened, bodyAfterReopen);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(bodyOpened && sourcePreserved && bodyAfterSource && saved && reopened && bodyAfterReopen ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"generated-id-reopen-runtime"))
	{
		wchar_t expected[128] = {};
		const DWORD expectedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_EXPECTED_ID", expected, _countof(expected));
		ShowView(DESC);
		MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLDocument3Ptr document3(document);
		MSHTML::IHTMLInputTextElementPtr id(document3 ? document3->getElementById(L"diID") : NULL);
		const bool descriptionCurrent = expectedLength > 0 && expectedLength < _countof(expected) && id && CString(static_cast<LPCWSTR>(id->value)) == expected;
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> xml(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(xml.data()));
		const CStringA expectedUtf8(CW2A(expected, CP_UTF8));
		const bool sourceCurrent = descriptionCurrent && strstr(xml.data(), expectedUtf8) != NULL;
		CStringA report; report.Format("description-current=%d\nsource-current=%d\n", descriptionCurrent, sourceCurrent);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(descriptionCurrent && sourceCurrent ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"description-custom-undo-probe"))
	{
		class ProbeUnit : public IOleUndoUnit {
			ULONG refs = 1;
			MSHTML::IHTMLInputTextElementPtr input;
			CString original, generated;
			bool restoreOriginal = true;
		public:
			int calls = 0; bool receivedManager = false;
			ProbeUnit(MSHTML::IHTMLInputTextElementPtr field, const CString& before, const CString& after)
				: input(field), original(before), generated(after) {}
			STDMETHOD(QueryInterface)(REFIID iid, void** result) override {
				if (!result) return E_POINTER;
				*result = NULL;
				if (iid != IID_IUnknown && iid != IID_IOleUndoUnit) return E_NOINTERFACE;
				*result = static_cast<IOleUndoUnit*>(this); AddRef(); return S_OK;
			}
			STDMETHOD_(ULONG, AddRef)() override { return ++refs; }
			STDMETHOD_(ULONG, Release)() override { const ULONG remaining = --refs; if (!remaining) delete this; return remaining; }
			STDMETHOD(Do)(IOleUndoManager* manager) override {
				++calls; receivedManager = manager != NULL;
				try {
					input->value = static_cast<LPCWSTR>(restoreOriginal ? original : generated);
					if (manager) { const HRESULT result = manager->Add(this); if (FAILED(result)) return result; }
					restoreOriginal = !restoreOriginal; return S_OK;
				} catch (const _com_error& error) { return error.Error(); }
			}
			STDMETHOD(GetDescription)(BSTR* value) override { if (!value) return E_POINTER; *value = SysAllocString(L"ID probe"); return *value ? S_OK : E_OUTOFMEMORY; }
			STDMETHOD(GetUnitType)(CLSID* clsid, LONG* id) override { if (!clsid || !id) return E_POINTER; *clsid = GUID_NULL; *id = 1; return S_OK; }
			STDMETHOD(OnNextAdd)() override { return S_OK; }
		};
		ShowView(DESC);
		MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLDocument3Ptr document3(document);
		MSHTML::IHTMLInputTextElementPtr field(document3 ? document3->getElementById(L"diID") : NULL);
		IServiceProviderPtr provider(document); CComPtr<IOleUndoManager> manager;
		const HRESULT service = provider ? provider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager)) : E_NOINTERFACE;
		const CString original = field ? CString(static_cast<LPCWSTR>(field->value)) : CString();
		const CString generated(L"probe-generated-id");
		ProbeUnit* unit = field ? new ProbeUnit(field, original, generated) : NULL;
		// Set up the edited state before registering our unit. Otherwise MSHTML
		// places its native edit above the probe and Undo never calls ProbeUnit.
		if (field) field->value = static_cast<LPCWSTR>(generated);
		const HRESULT added = manager && unit ? manager->Add(unit) : E_NOINTERFACE;
		OLECMD undo = { IDM_UNDO, 0 }; m_doc->m_body.QueryStatus(&undo, 1);
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool restored = field && CString(static_cast<LPCWSTR>(field->value)) == original;
		OLECMD redo = { IDM_REDO, 0 }; m_doc->m_body.QueryStatus(&redo, 1);
		SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
		const bool redone = field && CString(static_cast<LPCWSTR>(field->value)) == generated;
		CStringA report; report.Format("service=0x%08lX\nadd=0x%08lX\nundo-enabled=%d\nundo-restored=%d\nredo-enabled=%d\nredo-restored=%d\ncalls=%d\nmanager-received=%d\n",
			static_cast<unsigned long>(service), static_cast<unsigned long>(added), (undo.cmdf & OLECMDF_ENABLED) != 0, restored,
			(redo.cmdf & OLECMDF_ENABLED) != 0, redone, unit ? unit->calls : 0, unit && unit->receivedManager);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		if (unit) unit->Release();
		::PostQuitMessage(SUCCEEDED(service) && SUCCEEDED(added) && restored && redone ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"description-input-undo-probe"))
	{
		wchar_t requestedLayout[16] = {};
		const DWORD layoutLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_DESCRIPTION_LAYOUT", requestedLayout, _countof(requestedLayout));
		const bool layoutApplied = layoutLength && layoutLength < _countof(requestedLayout) && _Settings.GetDescriptionLayout() == requestedLayout;
		wchar_t requestedMode[16] = {};
		const DWORD modeLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_DESCRIPTION_MODE", requestedMode, _countof(requestedMode));
		const bool modeApplied = modeLength && modeLength < _countof(requestedMode) &&
			((wcscmp(requestedMode, L"portable") == 0 && DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable) ||
			 (wcscmp(requestedMode, L"installed") == 0 && DeploymentContext::CurrentMode() == DeploymentContext::Mode::Installed));
		const bool cleanImmediately = !DocChanged();
		const ULONGLONG pumpUntil = ::GetTickCount64() + 100;
		while (::GetTickCount64() < pumpUntil) {
			MSG message = {};
			while (::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessageW(&message); }
			::Sleep(1);
		}
		const bool cleanBeforeDescription = !DocChanged();
		const auto initialSavepoint = m_doc->CaptureUndoSavepoints();
		const long initialVersion = m_doc->m_body.GetVersionNumber();
		MSHTML::IHTMLDocument2Ptr initialDocument(m_doc->m_body.Document());
		MSHTML::IHTMLElementPtr initialBody(initialDocument ? initialDocument->all->item(L"fbw_body") : NULL);
		const CString initialBodyHtml(initialBody ? static_cast<LPCWSTR>(initialBody->innerHTML) : L"");
		const auto initialXml = m_doc->CreateDOMForAnalysis();
		auto initialText = [&](const wchar_t* path) -> CString {
			const MSXML2::IXMLDOMNodePtr node(initialXml ? initialXml->selectSingleNode(path) : NULL);
			return node ? CString(static_cast<LPCWSTR>(node->text)) : CString();
		};
		CString binaryText(initialText(L"/fb:FictionBook/fb:binary"));
		MSXML2::IXMLDOMElementPtr binaryElement(initialXml ? initialXml->selectSingleNode(L"/fb:FictionBook/fb:binary") : NULL);
		binaryText.Remove(L' '); binaryText.Remove(L'\r'); binaryText.Remove(L'\n'); binaryText.Remove(L'\t');
		const bool initialTitle = initialText(L"/fb:FictionBook/fb:description/fb:title-info/fb:book-title") == L"Original title";
		const bool initialAuthor = initialText(L"/fb:FictionBook/fb:description/fb:title-info/fb:author/fb:nickname") == L"Tester";
		const bool initialId = initialText(L"/fb:FictionBook/fb:description/fb:document-info/fb:id") == L"original-id";
		const bool initialBodyText = initialText(L"/fb:FictionBook/fb:body/fb:section/fb:p") == L"Body";
		const bool initialBinary = binaryElement && binaryText == L"AQIDBA==" &&
			CString(static_cast<LPCWSTR>(_bstr_t(binaryElement->getAttribute(L"id")))) == L"attachment" &&
			CString(static_cast<LPCWSTR>(_bstr_t(binaryElement->getAttribute(L"content-type")))) == L"application/octet-stream";
		const bool initialContentPreserved = initialTitle && initialAuthor && initialId && initialBodyText && initialBinary;
		ShowView(DESC);
		const bool initiallyClean = !DocChanged();
		const bool formInitiallyChanged = m_doc->m_body.IsFormChanged();
		MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLDocument3Ptr document3(document);
		MSHTML::IHTMLInputTextElementPtr title(document3 ? document3->getElementById(L"tiTitle") : NULL);
		CString before = title ? CString(static_cast<LPCWSTR>(title->value)) : CString();
		auto snapshotXml = [&]() -> CString {
			const auto snapshot = m_doc->CreateDOMForAnalysis();
			return snapshot ? CString(static_cast<LPCWSTR>(snapshot->xml)) : CString();
		};
		const CString snapshotBefore = snapshotXml();
		if (title) { MSHTML::IHTMLElement2Ptr element(title); if (element) element->focus(); title->select(); }
		const HWND focused = ::GetFocus();
		if (focused) ::SendMessageW(focused, WM_CHAR, L'X', 1);
		const CString edited = title ? CString(static_cast<LPCWSTR>(title->value)) : CString();
		const CString snapshotEdited = snapshotXml();
		OLECMD status = { IDM_UNDO, 0 }; m_doc->m_body.QueryStatus(&status, 1);
		const bool dirtyAfterEdit = DocChanged();
		IServiceProviderPtr provider(document); CComPtr<IOleUndoManager> manager;
		const HRESULT service = provider ? provider->QueryService(SID_SOleUndoManager,IID_IOleUndoManager,reinterpret_cast<void**>(&manager)) : E_NOINTERFACE;
		CComPtr<IEnumOleUndoUnits> units; const HRESULT enumerated = manager ? manager->EnumUndoable(&units) : E_NOINTERFACE;
		int unitCount = 0; CComPtr<IOleUndoUnit> unit;
		if (units) while (units->Next(1,&unit,NULL) == S_OK) { ++unitCount; unit.Release(); }
		SendMessage(WM_COMMAND,ID_EDIT_UNDO,0);
		const CString afterUndo = title ? CString(static_cast<LPCWSTR>(title->value)) : CString();
		const CString snapshotUndo = snapshotXml();
		const bool dirtyAfterUndo = DocChanged();
		OLECMD redo = { IDM_REDO, 0 }; m_doc->m_body.QueryStatus(&redo, 1);
		SendMessage(WM_COMMAND,ID_EDIT_REDO,0);
		const CString afterRedo = title ? CString(static_cast<LPCWSTR>(title->value)) : CString();
		const bool saved = m_doc->Save();
		const bool cleanAfterSave = saved && !DocChanged();
		if (title) { MSHTML::IHTMLElement2Ptr element(title); if (element) element->focus(); title->select(); }
		const HWND savedFocus = ::GetFocus();
		if (savedFocus) ::SendMessageW(savedFocus, WM_CHAR, L'Z', 1);
		const CString editedAfterSave = title ? CString(static_cast<LPCWSTR>(title->value)) : CString();
		const bool dirtyAfterSavedEdit = DocChanged();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const CString afterSavedUndo = title ? CString(static_cast<LPCWSTR>(title->value)) : CString();
		const bool dirtyAfterSavedUndo = DocChanged();
		MSHTML::IHTMLInputTextElementPtr keywords(document3 ? document3->getElementById(L"tiKwd") : NULL);
		const CString originalKeywords = keywords ? CString(static_cast<LPCWSTR>(keywords->value)) : CString();
		if (keywords) keywords->value = L"independent keyword edit";
		if (title) { MSHTML::IHTMLElement2Ptr element(title); if (element) element->focus(); title->select(); }
		if (::GetFocus()) ::SendMessageW(::GetFocus(), WM_CHAR, L'Q', 1);
		const bool fieldEditDirty = DocChanged();
		m_doc->ReconcileDescriptionSavepoint();
		const bool fieldReconcileDirty = DocChanged();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool fieldUndoRestored = title && CString(static_cast<LPCWSTR>(title->value)) == afterRedo;
		const bool fieldUndoDirty = DocChanged();
		const bool keywordRetained = keywords && CString(static_cast<LPCWSTR>(keywords->value)) == L"independent keyword edit";
		const bool independentFieldPreserved = fieldEditDirty && fieldReconcileDirty && fieldUndoRestored && fieldUndoDirty && keywordRetained;
		if (keywords) keywords->value = static_cast<LPCWSTR>(originalKeywords);
		const bool savedBeforeLanguage = m_doc->Save() && !DocChanged();
		MSHTML::IHTMLSelectElementPtr guardLanguage(document3 ? document3->getElementById(L"tiLang") : NULL);
		const CString originalLanguage = guardLanguage ? CString(static_cast<LPCWSTR>(guardLanguage->value)) : CString();
		if (guardLanguage) guardLanguage->value = originalLanguage == L"ru" ? L"en" : L"ru";
		const CString changedLanguage = guardLanguage ? CString(static_cast<LPCWSTR>(guardLanguage->value)) : CString();
		if (title) { MSHTML::IHTMLElement2Ptr element(title); if (element) element->focus(); title->select(); }
		if (::GetFocus()) ::SendMessageW(::GetFocus(), WM_CHAR, L'L', 1);
		const bool languageEditDirty = DocChanged();
		m_doc->ReconcileDescriptionSavepoint();
		const bool languageReconcileDirty = DocChanged();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool independentLanguagePreserved = savedBeforeLanguage && guardLanguage && changedLanguage != originalLanguage && languageEditDirty && languageReconcileDirty &&
			title && CString(static_cast<LPCWSTR>(title->value)) == afterRedo && CString(static_cast<LPCWSTR>(guardLanguage->value)) == changedLanguage && DocChanged();
		if (guardLanguage) guardLanguage->value = static_cast<LPCWSTR>(originalLanguage);
		const bool savedBeforeBinary = m_doc->Save() && !DocChanged();
		MSHTML::IHTMLElementPtr binaryContainer(document3 ? document3->getElementById(L"binobj") : NULL);
		MSHTML::IHTMLElementCollectionPtr binaryNodes(binaryContainer ? MSHTML::IHTMLElement2Ptr(binaryContainer)->getElementsByTagName(L"DIV") : NULL);
		IDispatchPtr binaryDispatch;
		std::shared_ptr<const CComVariant> originalPayload;
		for (long index = 0; binaryNodes && index < binaryNodes->length && !originalPayload; ++index) {
			IDispatchPtr candidate(binaryNodes->item(_variant_t(index), _variant_t()));
			originalPayload = m_doc->m_binaryStore.payloads.Snapshot(candidate);
			if (originalPayload) binaryDispatch = candidate;
		}
		CComVariant changedPayload;
		changedPayload.vt = VT_ARRAY | VT_UI1; changedPayload.parray = ::SafeArrayCreateVector(VT_UI1, 0, 4);
		if (changedPayload.parray) { for (LONG index = 0; index < 4; ++index) { BYTE value = static_cast<BYTE>(index + 5); ::SafeArrayPutElement(changedPayload.parray, &index, &value); } }
		const HRESULT binaryChange = originalPayload && changedPayload.parray ? m_doc->m_binaryStore.payloads.Assign(binaryDispatch, std::make_shared<CComVariant>(changedPayload)) : E_FAIL;
		if (title) { MSHTML::IHTMLElement2Ptr element(title); if (element) element->focus(); title->select(); }
		if (::GetFocus()) ::SendMessageW(::GetFocus(), WM_CHAR, L'B', 1);
		const bool binaryEditDirty = DocChanged();
		m_doc->ReconcileDescriptionSavepoint();
		const bool binaryReconcileDirty = DocChanged();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool binaryUndoRestored = title && CString(static_cast<LPCWSTR>(title->value)) == afterRedo;
		const bool binaryUndoDirty = DocChanged();
		const bool independentBinaryPreserved = savedBeforeBinary && SUCCEEDED(binaryChange) && binaryEditDirty && binaryReconcileDirty && binaryUndoRestored && binaryUndoDirty;
		if (originalPayload) m_doc->m_binaryStore.payloads.Assign(binaryDispatch, originalPayload);
		const bool savedBeforeBody = m_doc->Save() && !DocChanged();
		MSHTML::IHTMLElementPtr editorBody(document3 ? document3->getElementById(L"fbw_body") : NULL);
		MSHTML::IHTMLElementCollectionPtr paragraphs(editorBody ? MSHTML::IHTMLElement2Ptr(editorBody)->getElementsByTagName(L"P") : NULL);
		MSHTML::IHTMLElementPtr bodyParagraph(paragraphs && paragraphs->length ? paragraphs->item(_variant_t(0L), _variant_t()) : NULL);
		const CString oldBodyText = bodyParagraph ? CString(static_cast<LPCWSTR>(bodyParagraph->innerText)) : CString();
		if (bodyParagraph) bodyParagraph->innerText = static_cast<LPCWSTR>(oldBodyText + L" pending body edit");
		if (title) { MSHTML::IHTMLElement2Ptr element(title); if (element) element->focus(); title->select(); }
		if (::GetFocus()) ::SendMessageW(::GetFocus(), WM_CHAR, L'W', 1);
		const bool bodyEditDirty = DocChanged();
		m_doc->ReconcileDescriptionSavepoint();
		const bool bodyReconcileDirty = DocChanged();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool independentBodyPreserved = savedBeforeBody && bodyParagraph && title && bodyEditDirty && bodyReconcileDirty &&
			CString(static_cast<LPCWSTR>(title->value)) == afterRedo &&
			CString(static_cast<LPCWSTR>(bodyParagraph->innerText)) == oldBodyText + L" pending body edit" && DocChanged();
		const CString beforeLanguage = snapshotXml();
		MSHTML::IHTMLSelectElementPtr language(document3 ? document3->getElementById(L"tiLang") : NULL);
		const CString languageBefore = language ? CString(static_cast<LPCWSTR>(language->value)) : CString();
		if (language) language->value = languageBefore == L"ru" ? L"en" : L"ru";
		const CString languageAfter = language ? CString(static_cast<LPCWSTR>(language->value)) : CString();
		const CString afterLanguage = snapshotXml();
		CStringA report; report.Format("input-focused=%d\ninput-edited=%d\ninput-dirty=%d\nsnapshot-before-present=%d\nsnapshot-changed=%d\nsnapshot-undo-restored=%d\nlanguage-changed=%d\nsnapshot-language-changed=%d\nundo-enabled=%d\nundo-units=%d\nundo-restored=%d\nundo-dirty=%d\nredo-enabled=%d\nredo-restored=%d\nservice=0x%08lX\nenumerated=0x%08lX\n",
			focused != NULL, edited != before, dirtyAfterEdit, !snapshotBefore.IsEmpty(), snapshotEdited != snapshotBefore, snapshotUndo == snapshotBefore, language && languageBefore != languageAfter, beforeLanguage != afterLanguage, (status.cmdf & OLECMDF_ENABLED) != 0, unitCount, afterUndo == before,
			dirtyAfterUndo, (redo.cmdf & OLECMDF_ENABLED) != 0, afterRedo == edited, static_cast<unsigned long>(service), static_cast<unsigned long>(enumerated));
		report.AppendFormat("clean-immediately=%d\nclean-before-description=%d\ninitially-clean=%d\ninitial-form-changed=%d\nsaved=%d\nsaved-clean=%d\nsaved-edit-changed=%d\nsaved-edit-dirty=%d\nsaved-undo-restored=%d\nsaved-undo-dirty=%d\n", cleanImmediately, cleanBeforeDescription, initiallyClean, formInitiallyChanged, saved, cleanAfterSave, editedAfterSave != afterRedo, dirtyAfterSavedEdit, afterSavedUndo == afterRedo, dirtyAfterSavedUndo);
		report.AppendFormat("initial-saved-version=%ld\ninitial-current-version=%ld\ninitial-body-equal=%d\ninitial-body-snapshot=%d\n", initialSavepoint.savedVersion, initialVersion, initialSavepoint.hasSaved && initialBodyHtml == static_cast<LPCWSTR>(initialSavepoint.savedHtml), initialSavepoint.hasSaved);
		report.AppendFormat("initial-content-preserved=%d\n", initialContentPreserved);
		report.AppendFormat("mode-applied=%d\nlayout-applied=%d\nindependent-language-preserved=%d\n", modeApplied, layoutApplied, independentLanguagePreserved);
		report.AppendFormat("independent-field-preserved=%d\nindependent-binary-preserved=%d\nindependent-body-preserved=%d\n", independentFieldPreserved, independentBinaryPreserved, independentBodyPreserved);
		report.AppendFormat("field-undo-restored=%d\nfield-undo-dirty=%d\nkeyword-retained=%d\nsaved-before-binary=%d\nbinary-change=0x%08lX\nbinary-undo-restored=%d\nbinary-undo-dirty=%d\n", fieldUndoRestored, fieldUndoDirty, keywordRetained, savedBeforeBinary, static_cast<unsigned long>(binaryChange), binaryUndoRestored, binaryUndoDirty);
		report.AppendFormat("initial-title=%d\ninitial-author=%d\ninitial-id=%d\ninitial-body-text=%d\ninitial-binary=%d\n", initialTitle, initialAuthor, initialId, initialBodyText, initialBinary);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(modeApplied && layoutApplied && initialContentPreserved && independentLanguagePreserved && focused && edited != before && dirtyAfterEdit && (status.cmdf & OLECMDF_ENABLED) && unitCount > 0 &&
			afterUndo == before && (redo.cmdf & OLECMDF_ENABLED) && afterRedo == edited && saved && cleanAfterSave && editedAfterSave != afterRedo && dirtyAfterSavedEdit && afterSavedUndo == afterRedo && independentFieldPreserved && independentBinaryPreserved && independentBodyPreserved && SUCCEEDED(service) && SUCCEEDED(enumerated) ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"generated-id-runtime"))
	{
		ShowView(SOURCE);
		ShowView(DESC);
		m_doc->MarkSavePoint();
		MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLDocument3Ptr document3(document);
		MSHTML::IHTMLInputTextElementPtr id(document3 ? document3->getElementById(L"diID") : NULL);
		MSHTML::IHTMLWindow2Ptr window(document ? document->parentWindow : NULL);
		const CString before = id ? CString(static_cast<LPCWSTR>(id->value)) : CString();
		const bool initiallyClean = !DocChanged();
		auto canUndo = [&]() { OLECMD command = { IDM_UNDO, 0 }; m_doc->m_body.QueryStatus(&command, 1); return (command.cmdf & OLECMDF_ENABLED) != 0; };
		auto undoUnits = [&]() {
			IServiceProviderPtr provider(document);
			CComPtr<IOleUndoManager> manager;
			if (!provider || FAILED(provider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager))) || !manager) return -1;
			CComPtr<IEnumOleUndoUnits> units;
			if (FAILED(manager->EnumUndoable(&units)) || !units) return -1;
			int count = 0; CComPtr<IOleUndoUnit> unit;
			while (units->Next(1, &unit, NULL) == S_OK) { ++count; unit.Release(); }
			return count;
		};
		const bool undoBefore = canUndo();
		const int undoUnitsBefore = undoUnits();
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", L"description-id-add");
		const HRESULT failedAdd = m_doc->m_body.SetGeneratedDocumentId(CComBSTR(L"injected-id"));
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", NULL);
		const bool failureValueRestored = id && CString(static_cast<LPCWSTR>(id->value)) == before;
		const bool failureClean = !DocChanged();
		const int failureUndoUnits = undoUnits();
		const bool failureCanUndo = canUndo();
		const bool failureRolledBack = FAILED(failedAdd) && failureValueRestored && failureClean && failureUndoUnits == undoUnitsBefore && failureCanUndo == undoBefore;
		const HRESULT cancelAction = window ? static_cast<HRESULT>(window->execScript(_bstr_t(L"window.AskYesNo=function(){return false;}; NewDocumentID('');"), _bstr_t(L"JScript"))) : E_NOINTERFACE;
		const bool canceledClean = SUCCEEDED(cancelAction) && id && CString(static_cast<LPCWSTR>(id->value)) == before && !DocChanged();
		const HRESULT action = window ? static_cast<HRESULT>(window->execScript(_bstr_t(L"window.AskYesNo=function(){return true;}; NewDocumentID('');"), _bstr_t(L"JScript"))) : E_NOINTERFACE;
		const CString after = id ? CString(static_cast<LPCWSTR>(id->value)) : CString();
		const bool generated = SUCCEEDED(action) && !after.IsEmpty() && after != before;
		const bool undoAfter = canUndo();
		const int undoUnitsAfter = undoUnits();
		const bool dirty = DocChanged();
		m_doc->m_body.SetFocus();
		if (id) MSHTML::IHTMLElement2Ptr(id)->focus();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool undoRestored = id && CString(static_cast<LPCWSTR>(id->value)) == before;
		ShowView(SOURCE);
		const sptr_t undoLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> undoXml(static_cast<size_t>(undoLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, undoLength + 1, reinterpret_cast<LPARAM>(undoXml.data()));
		const CStringA originalId(CW2A(before, CP_UTF8));
		const bool undoSourceCurrent = undoRestored && strstr(undoXml.data(), originalId) != NULL;
		ShowView(DESC);
		document = m_doc->m_body.Document(); document3 = document;
		id = document3 ? document3->getElementById(L"diID") : NULL;
		m_doc->m_body.SetFocus();
		if (id) MSHTML::IHTMLElement2Ptr(id)->focus();
		OLECMD redoStatus = { IDM_REDO, 0 }; m_doc->m_body.QueryStatus(&redoStatus, 1);
		SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
		const bool redoRestored = id && CString(static_cast<LPCWSTR>(id->value)) == after;
		const HRESULT secondAction = window ? static_cast<HRESULT>(window->execScript(_bstr_t(L"NewDocumentID('');"), _bstr_t(L"JScript"))) : E_NOINTERFACE;
		const CString second = id ? CString(static_cast<LPCWSTR>(id->value)) : CString();
		const bool secondGenerated = SUCCEEDED(secondAction) && !second.IsEmpty() && second != after;
		IServiceProviderPtr historyProvider(document);
		CComPtr<IOleUndoManager> historyManager;
		const bool historyAvailable = historyProvider && SUCCEEDED(historyProvider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&historyManager))) && historyManager;
		auto history = [&](bool redo, std::vector<CComPtr<IOleUndoUnit>>& result) {
			CComPtr<IEnumOleUndoUnits> list;
			if (!historyAvailable || FAILED(redo ? historyManager->EnumRedoable(&list) : historyManager->EnumUndoable(&list)) || !list) return false;
			for (;;) { CComPtr<IOleUndoUnit> unit; const HRESULT hr = list->Next(1, &unit, NULL); if (hr == S_FALSE) return true; if (FAILED(hr)) return false; result.push_back(unit); }
		};
		std::vector<CComPtr<IOleUndoUnit>> beforeUndoFailure, beforeRedoFailure, afterUndoFailure, afterRedoFailure;
		const bool undoFailureSeeded = history(false, beforeUndoFailure) && history(true, beforeRedoFailure) && !beforeUndoFailure.empty();
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", L"description-id-undo-add");
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", NULL);
		const bool undoFailureValuePreserved = id && CString(static_cast<LPCWSTR>(id->value)) == second;
		const bool undoFailureHistoryPreserved = undoFailureSeeded && history(false, afterUndoFailure) && history(true, afterRedoFailure) &&
			beforeUndoFailure == afterUndoFailure && beforeRedoFailure == afterRedoFailure && canUndo();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool secondUndone = id && CString(static_cast<LPCWSTR>(id->value)) == after;
		std::vector<CComPtr<IOleUndoUnit>> oldUndo, oldRedo, newUndo, newRedo;
		const bool historySeeded = history(false, oldUndo) && history(true, oldRedo) && !oldUndo.empty() && !oldRedo.empty();
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", L"description-id-add");
		const HRESULT failedWithHistory = m_doc->m_body.SetGeneratedDocumentId(CComBSTR(L"injected-with-history"));
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", NULL);
		const bool failureHistoryPreserved = historySeeded && FAILED(failedWithHistory) && id && CString(static_cast<LPCWSTR>(id->value)) == after &&
			history(false, newUndo) && history(true, newRedo) && oldUndo == newUndo && oldRedo == newRedo;
		SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
		const bool secondRedone = id && CString(static_cast<LPCWSTR>(id->value)) == second;
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool firstRetained = id && CString(static_cast<LPCWSTR>(id->value)) == after;
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> xml(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(xml.data()));
		const CStringA newId(CW2A(after, CP_UTF8));
		const bool sourceCurrent = generated && strstr(xml.data(), newId) != NULL;
		const bool saved = sourceCurrent && SaveFile(false) == OK;
		const bool cleanAfterSave = saved && !DocChanged();
		MSXML2::IXMLDOMDocument2Ptr reopened;
		VARIANT_BOOL loaded = VARIANT_FALSE;
		const bool reopenedOk = saved && SUCCEEDED(reopened.CreateInstance(__uuidof(MSXML2::DOMDocument60))) &&
			SUCCEEDED(reopened->raw_load(CComVariant(m_doc->m_filename), &loaded)) && loaded == VARIANT_TRUE;
		const CString reopenedXml = reopenedOk ? CString(static_cast<LPCWSTR>(reopened->xml)) : CString();
		const bool persisted = reopenedOk && reopenedXml.Find(after) >= 0;
		CStringA report; report.Format("initially-clean=%d\ncanceled-clean=%d\ngenerated=%d\ndirty=%d\nsource-current=%d\nsaved=%d\nclean-after-save=%d\npersisted=%d\n", initiallyClean, canceledClean, generated, dirty, sourceCurrent, saved, cleanAfterSave, persisted);
		report.AppendFormat("undo-before=%d\nundo-after=%d\nundo-units-before=%d\nundo-units-after=%d\nundo-restored=%d\nundo-source-current=%d\nredo-enabled=%d\nredo-restored=%d\n", undoBefore, undoAfter, undoUnitsBefore, undoUnitsAfter, undoRestored, undoSourceCurrent, (redoStatus.cmdf & OLECMDF_ENABLED) != 0, redoRestored);
		report.AppendFormat("second-generated=%d\nsecond-undone=%d\nsecond-redone=%d\nfirst-retained=%d\n", secondGenerated, secondUndone, secondRedone, firstRetained);
		report.AppendFormat("add-failure-rolled-back=%d\nadd-failure-hr=0x%08lX\nadd-failure-value-restored=%d\nadd-failure-clean=%d\nadd-failure-undo-units=%d\nadd-failure-can-undo=%d\n", failureRolledBack, static_cast<unsigned long>(failedAdd), failureValueRestored, failureClean, failureUndoUnits, failureCanUndo);
		report.AppendFormat("undo-failure-value-preserved=%d\nundo-failure-history-preserved=%d\n", undoFailureValuePreserved, undoFailureHistoryPreserved);
		report.AppendFormat("add-failure-existing-history-preserved=%d\n", failureHistoryPreserved);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(initiallyClean && failureRolledBack && canceledClean && generated && dirty && undoAfter && undoRestored && undoSourceCurrent && (redoStatus.cmdf & OLECMDF_ENABLED) && redoRestored && secondGenerated && undoFailureValuePreserved && undoFailureHistoryPreserved && secondUndone && failureHistoryPreserved && secondRedone && firstRetained && sourceCurrent && saved && cleanAfterSave && persisted ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"validation-navigation-runtime"))
	{
		CStringA report;
		bool passed = true;
		auto drainMessages = []() {
			MSG pending = {};
			while (::PeekMessageW(&pending, NULL, 0, 0, PM_REMOVE)) {
				if (pending.message == WM_QUIT) { ::PostQuitMessage(static_cast<int>(pending.wParam)); break; }
				::TranslateMessage(&pending);
				::DispatchMessageW(&pending);
			}
		};
		auto check = [&](const char* name, bool value) {
			report.AppendFormat("%s=%d\n", name, value);
			passed = value && passed;
		};
		auto sourcePosition = [&](int line, int column) -> sptr_t {
			if (line <= 0 || column <= 0 || line > m_source.SendMessage(SCI_GETLINECOUNT)) return -1;
			const auto start = m_source.SendMessage(SCI_POSITIONFROMLINE, line - 1);
			const auto end = m_source.SendMessage(SCI_GETLINEENDPOSITION, line - 1);
			const std::string text = FbeScripts::SourceBytes(m_source).substr(start, end - start);
			const CStringW utf16(CA2W(text.c_str(), CP_UTF8));
			const CStringW prefix = utf16.Left(column - 1);
			return start + ::WideCharToMultiByte(CP_UTF8, 0, prefix, prefix.GetLength(), NULL, 0, NULL, NULL);
		};
		auto validate = [&](const char* name, EditorView view, bool folded, int relative) {
			int line = 0, column = 0;
			const bool invalid = view == SOURCE ? !m_doc->SetXMLAndValidate(m_source, true, line, column) : !m_doc->Validate(line, column);
			const bool dirty = DocChanged();
			const std::string before = view == SOURCE ? FbeScripts::SourceBytes(m_source) : std::string();
			const auto undo = m_source.SendMessage(SCI_GETUNDOCURRENT);
			const auto actions = m_source.SendMessage(SCI_GETUNDOACTIONS);
			const auto saved = m_source.SendMessage(SCI_GETUNDOSAVEPOINT);
			const auto selection = m_source.SendMessage(SCI_GETCURRENTPOS);
			const bool wasFolded = folded && line > 1 && !m_source.SendMessage(SCI_GETLINEVISIBLE, line - 1);
			SendMessage(WM_COMMAND, ID_FILE_VALIDATE, 0);
			const auto immediate = m_source.SendMessage(SCI_GETCURRENTPOS);
			drainMessages();
			const auto expected = sourcePosition(line, column);
			const auto caret = m_source.SendMessage(SCI_GETCURRENTPOS);
			report.AppendFormat("%s-position=line:%d,column:%d,expected:%Id,immediate:%Id,final:%Id\n", name, line, column, expected, immediate, caret);
			const bool history = view != SOURCE || (before == FbeScripts::SourceBytes(m_source) &&
				undo == m_source.SendMessage(SCI_GETUNDOCURRENT) && actions == m_source.SendMessage(SCI_GETUNDOACTIONS) &&
				saved == m_source.SendMessage(SCI_GETUNDOSAVEPOINT));
			const bool direction = relative == 0 || (relative < 0 ? expected < selection : expected > selection);
			const bool focused = ::GetFocus() == m_source.m_hWnd;
			const bool visible = m_source.SendMessage(SCI_GETLINEVISIBLE, line - 1) != 0;
			const bool annotated = m_source.SendMessage(SCI_EOLANNOTATIONGETTEXT, line - 1) > 0;
			const bool dirtyPreserved = DocChanged() == dirty;
			report.AppendFormat("%s-state=invalid:%d,source:%d,focus:%d,visible:%d,annotation:%d,folded:%d,dirty:%d,history:%d,direction:%d\n",
				name, invalid, IsSourceActive(), focused, visible, annotated, wasFolded, dirtyPreserved, history, direction);
			check(name, invalid && IsSourceActive() && expected >= 0 && immediate == expected && caret == expected &&
				m_source.SendMessage(SCI_GETANCHOR) == expected && focused && visible && annotated && (!folded || wasFolded) &&
				dirtyPreserved && history && direction);
		};
		auto visualError = [&](const char* name, EditorView view, const wchar_t* badId, bool collapsed) {
			ShowView(BODY);
			MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			MSHTML::IHTMLDocument3Ptr document3(document);
			MSHTML::IHTMLElementPtr bad(document3->getElementById(badId));
			MSHTML::IHTMLElementPtr target(document3->getElementById(L"body-source-repeat"));
			MSHTML::IHTMLBodyElementPtr body(document->body);
			if (!bad || !target || !body) { check(name, false); return; }
			bad->id = L"invalid XML id";
			if (view == DESC) {
				ShowView(DESC);
				MSHTML::IHTMLElementPtr title(document3->getElementById(L"tiTitle"));
				if (!title) { check(name, false); return; }
				MSHTML::IHTMLElement2Ptr(title)->focus();
				MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLInputElementPtr(title)->createTextRange());
				if (collapsed) range->collapse(VARIANT_TRUE);
				range->select();
				drainMessages();
			} else {
				MSHTML::IHTMLTxtRangePtr range(body->createTextRange());
				if (view == BODY) range->moveToElementText(target);
				if (collapsed) range->collapse(VARIANT_TRUE);
				range->select();
			}
			MSHTML::IHTMLElementPtr root(document3->getElementById(L"fbw_body"));
			const CString html = root ? CString(static_cast<LPCWSTR>(root->innerHTML)) : CString();
			CComPtr<IOleUndoManager> manager;
			IServiceProviderPtr services(document);
			if (services) services->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager));
			auto countHistory = [&](bool redo) {
				CComPtr<IEnumOleUndoUnits> units;
				if (!manager || FAILED(redo ? manager->EnumRedoable(&units) : manager->EnumUndoable(&units)) || !units) return -1;
				int count = 0;
				for (CComPtr<IOleUndoUnit> unit; units->Next(1, &unit, NULL) == S_OK; unit.Release()) ++count;
				return count;
			};
			const int undo = countHistory(false), redo = countHistory(true);
			const bool dirty = DocChanged();
			validate(name, view, false, 0);
			const CStringA stateName = CStringA(name) + "-visual-state";
			check(stateName, root && !html.IsEmpty() && CString(static_cast<LPCWSTR>(root->innerHTML)) == html &&
				undo >= 0 && redo >= 0 && countHistory(false) == undo && countHistory(true) == redo && DocChanged() == dirty);
			ShowView(BODY);
			bad->id = badId;
		};
		visualError("body-error-before-selection", BODY, L"body-source-unicode", false);
		visualError("body-error-after-selection", BODY, L"body-source-caret", false);
		visualError("body-error-after-cleared-selection", BODY, L"body-source-caret", true);
		visualError("description-error-with-selection", DESC, L"body-source-caret", false);
		visualError("description-error-without-selection", DESC, L"body-source-caret", true);
		ShowView(SOURCE);
		const std::string malformed = u8"<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\">\r\n"
			"<description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author>"
			"<book-title>Validation</book-title><lang>en</lang></title-info><document-info>"
			"<author><first-name>T</first-name><last-name>T</last-name></author><date>2026</date><id>validation-test</id>"
			"<version>1.0</version></document-info></description>\r\n<body><section>\r\n"
			"<p>MARKER \u0416\U0001F642</wrong>\r\n</section></body></FictionBook>";
		m_source.SendMessage(SCI_SELECTALL);
		m_source.SendMessage(SCI_BEGINUNDOACTION);
		m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(malformed.c_str()));
		m_source.SendMessage(SCI_ENDUNDOACTION);
		m_source.SendMessage(SCI_BEGINUNDOACTION);
		m_source.SendMessage(SCI_APPENDTEXT, 1, reinterpret_cast<LPARAM>(" "));
		m_source.SendMessage(SCI_ENDUNDOACTION);
		m_source.SendMessage(SCI_UNDO);
		drainMessages();
		check("source-fixture-and-history", FbeScripts::SourceBytes(m_source) == malformed &&
			m_source.SendMessage(SCI_CANUNDO) && m_source.SendMessage(SCI_CANREDO));
		const auto marker = malformed.find("MARKER");
		const auto targetLine = m_source.SendMessage(SCI_LINEFROMPOSITION, marker);
		m_source.SendMessage(SCI_SETSEL, marker, marker + 2);
		validate("source-error-after-selection", SOURCE, false, 1);
		m_source.SendMessage(SCI_SETEMPTYSELECTION, m_source.SendMessage(SCI_GETLENGTH));
		auto foldParent = m_source.SendMessage(SCI_GETFOLDPARENT, targetLine);
		if (foldParent < 0 && targetLine > 0) {
			foldParent = targetLine - 1;
			m_source.SendMessage(SCI_SETFOLDLEVEL, foldParent, SC_FOLDLEVELBASE | SC_FOLDLEVELHEADERFLAG);
			m_source.SendMessage(SCI_SETFOLDLEVEL, targetLine, SC_FOLDLEVELBASE + 1);
		}
		if (foldParent >= 0) {
			m_source.SendMessage(SCI_SETFOLDEXPANDED, foldParent, 0);
			m_source.SendMessage(SCI_HIDELINES, foldParent + 1, targetLine);
		}
		validate("source-error-before-caret-folded", SOURCE, true, -1);
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Flush(); output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"body-source-transition-runtime"))
	{
		FB::Doc* const originalDocument = m_doc;
		ShowView(BODY);
		RECT browserHost = {}; ::GetClientRect(m_doc->m_body, &browserHost);
		::MoveWindow(m_doc->m_body, 0, 0, browserHost.right + 17, browserHost.bottom + 13, FALSE);
		HWND browserChild = ::GetWindow(m_doc->m_body, GW_CHILD);
		RECT childBounds = {}, resizedClient = {};
		::GetClientRect(m_doc->m_body, &resizedClient);
		if (browserChild) { ::GetWindowRect(browserChild, &childBounds); ::MapWindowPoints(NULL, m_doc->m_body, reinterpret_cast<POINT*>(&childBounds), 2); }
		const bool bodyBrowserFits = browserChild && ::EqualRect(&childBounds, &resizedClient);
		m_view.FitPane(m_doc->m_body);
		const wchar_t* const unicodeMarker = L"\x0413\x0420\x0410\x041D\x042C_UNICODE";
		// Exercise the actual MSHTML selection -> Scintilla selection -> MSHTML
		// selection path before the legacy source-edit checks below.  The fixture
		// deliberately includes Unicode, repeated text and inline boundaries: a
		// source position alone cannot prove that these ranges survived a view
		// transition.
		auto selectBodyRange = [&](const wchar_t* elementId, const wchar_t* beginMarker, const wchar_t* endMarker, bool collapsed)
		{
			MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			MSHTML::IHTMLDocument3Ptr document3(document);
			MSHTML::IHTMLBodyElementPtr body(document ? document->body : NULL);
			MSHTML::IHTMLElementPtr element(document3 ? document3->getElementById(elementId) : NULL);
			if (!body || !element) return false;
			MSHTML::IHTMLTxtRangePtr begin(body->createTextRange());
			MSHTML::IHTMLTxtRangePtr end(body->createTextRange());
			if (!begin || !end) return false;
			begin->moveToElementText(element); end->moveToElementText(element);
			const bool wholeElement = beginMarker == NULL || *beginMarker == L'\0';
			if (!wholeElement && !begin->findText(beginMarker, 0, 0)) return false;
			if (collapsed)
				begin->collapse(VARIANT_TRUE);
			else
			{
				if (!wholeElement && (!end->findText(endMarker, 0, 0) || FAILED(begin->setEndPoint(L"EndToEnd", end)))) return false;
			}
			begin->select();
			return true;
		};
		auto selectedBodyText = [&]()
		{
			MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			MSHTML::IHTMLSelectionObjectPtr selection(document ? document->selection : NULL);
			MSHTML::IHTMLTxtRangePtr range(selection ? selection->createRange() : NULL);
			return range ? CString(static_cast<LPCWSTR>(range->text)) : CString();
		};
		CStringA selectionRoundTripDiagnostics;
		auto roundTripBodySelection = [&](const wchar_t* elementId, const wchar_t* beginMarker, const wchar_t* endMarker, const wchar_t* expectedText, bool collapsed)
		{
			const bool selected = selectBodyRange(elementId, beginMarker, endMarker, collapsed);
			if (!selected) { selectionRoundTripDiagnostics.AppendFormat("%S=select;", elementId); return false; }
			const CString before(selectedBodyText());
			ShowView(SOURCE);
			const sptr_t sourceStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
			const sptr_t sourceEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
			const bool sourceSelection = IsSourceActive() && m_editor_selection_state.BodySource().bodyToSourceTransferred &&
				sourceStart >= 0 && sourceEnd >= sourceStart && (collapsed ? sourceStart == sourceEnd : sourceEnd > sourceStart);
			const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
			std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
			m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
			const CStringA expectedUtf8(CW2A(expectedText, CP_UTF8));
			const bool sourceContainsExpected = collapsed || (sourceSelection && CStringA(source.data() + sourceStart,
				static_cast<int>(sourceEnd - sourceStart)).Find(expectedUtf8) >= 0);
			ShowView(BODY);
			const CString after(selectedBodyText());
			// IHTMLTxtRange::text omits inline markup content for an outer paragraph
			// range.  Its UTF-8 source range above is the authoritative check for
			// this case; the visual comparison still proves that the same range came
			// back after the round trip.
			const bool outerInlineRange = wcscmp(elementId, L"body-source-inline") == 0;
			const bool beforeMatches = collapsed ? before.IsEmpty() : (outerInlineRange ? !before.IsEmpty() : before.Find(expectedText) >= 0);
			const bool afterMatches = collapsed ? after.IsEmpty() : (outerInlineRange ? !after.IsEmpty() : after.Find(expectedText) >= 0);
			const bool exactRoundTrip = before == after;
			selectionRoundTripDiagnostics.AppendFormat("%S=%d/%d/%d/%d/%d/%d;", elementId, sourceSelection, sourceContainsExpected, beforeMatches, afterMatches, exactRoundTrip, !IsSourceActive());
			return sourceSelection && sourceContainsExpected && !IsSourceActive() && beforeMatches && afterMatches && exactRoundTrip;
		};
		const bool titleSelection = roundTripBodySelection(L"body-source-title", L"TITLE_BEGIN", L"TITLE_END", L"TITLE_BEGIN title selection TITLE_END", false);
		// A second entry must retain the XML snapshot, and moving the selection
		// in the unchanged Source buffer must still map the new Unicode endpoint.
		bool repeatedSnapshotReused = false;
		bool movedSourceSelection = false;
		bool sourceSelectionAfterSynchronization = false;
		bool presentationVersionChanged = false;
		{
			const auto snapshot = m_source_view_session.DiagnosticSelectionSnapshot();
			const MSHTML::IHTMLDocument3Ptr html(m_doc->m_body.Document());
			const MSHTML::IHTMLStyleElementPtr style(html->getElementById(L"fbe-runtime-body-colors"));
			const MSHTML::IHTMLStyleSheetPtr sheet(style ? style->styleSheet : NULL);
			_bstr_t originalCss;
			if (sheet) {
				// Runtime stylesheet updates are presentation markup outside the
				// serialized FB2 body/description. Add a rule matching no element.
				originalCss = sheet->cssText;
				const CString changedCss = CString(static_cast<LPCWSTR>(originalCss)) +
					L" .fbe-source-parity-probe { color: #123456; }";
				sheet->cssText = static_cast<LPCWSTR>(changedCss);
				presentationVersionChanged = m_doc->DocRelChanged();
			}
			ShowView(SOURCE);
			// MSHTML versions differ in whether a stylesheet edit advances the
			// markup counter. The Source identity must survive the UI-only edit
			// in both cases; report the counter behavior separately.
			repeatedSnapshotReused = IsSourceActive() && snapshot &&
				m_source_view_session.DiagnosticSelectionSnapshot() == snapshot;
			const CStringA marker(CW2A(unicodeMarker, CP_UTF8));
			const std::string source = FbeScripts::SourceBytes(m_source);
			const size_t offset = source.find(marker.GetString());
			if (offset != std::string::npos) {
				const sptr_t originalStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
				const sptr_t originalEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
				m_source.SendMessage(SCI_SETSEL, static_cast<sptr_t>(offset),
					static_cast<sptr_t>(offset + marker.GetLength()));
				const bool synchronized = SourceToHTML() && IsSourceActive() &&
					m_editor_selection_state.BodyRange() &&
					U::scmp(m_editor_selection_state.BodyRange()->text, unicodeMarker) == 0;
				// Synchronizing for Save while still in Source changes the stored
				// HTML range. Revisiting the original byte range must remap it.
				m_source.SendMessage(SCI_SETSEL, originalStart, originalEnd);
				ShowView(BODY);
				sourceSelectionAfterSynchronization = synchronized && !IsSourceActive() &&
					selectedBodyText() == L"TITLE_BEGIN title selection TITLE_END";
				ShowView(SOURCE);
				m_source.SendMessage(SCI_SETSEL, static_cast<sptr_t>(offset),
					static_cast<sptr_t>(offset + marker.GetLength()));
				ShowView(BODY);
				movedSourceSelection = !IsSourceActive() &&
					m_editor_selection_state.BodySource().sourceToBodyTransferred && selectedBodyText() == unicodeMarker;
			}
			if (IsSourceActive()) ShowView(BODY);
			if (sheet) sheet->cssText = originalCss;
		}
		const bool annotationSelection = roundTripBodySelection(L"body-source-annotation", L"ANNOTATION_BEGIN", L"ANNOTATION_END", L"ANNOTATION_BEGIN annotation selection ANNOTATION_END", false);
		const bool titleCaretSelection = roundTripBodySelection(L"body-source-title", L"TITLE_BEGIN", L"TITLE_BEGIN", L"", true);

		const bool unicodeInlineSelection = roundTripBodySelection(L"body-source-unicode", L"UNICODE_BEGIN", L"UNICODE_END", unicodeMarker, false);
		const bool inlineSelection = roundTripBodySelection(L"body-source-inline", L"PREFIX", L"SUFFIX", L"PREFIX", false);
		const bool repeatedTextSelection = roundTripBodySelection(L"body-source-repeat", L"REPEAT_TOKEN", L"REPEAT_TOKEN_REPEAT_END", L"REPEAT_TOKEN middle REPEAT_TOKEN_REPEAT_END", false);
		const bool tagBoundarySelection = roundTripBodySelection(L"body-source-boundary", L"BOUNDARY_BEGIN", L"BOUNDARY_END", L"BOUNDARY_BEGIN", false);
		const bool paragraphPairSelection = roundTripBodySelection(L"body-source-pair", L"P_TO_P_BEGIN", L"P_TO_P_END", L"P_TO_P_BEGIN first paragraph", false);
		const bool nestedSectionSelection = roundTripBodySelection(L"body-source-nested", L"NESTED_BEGIN", L"NESTED_END", L"NESTED_BEGIN nested section NESTED_END", false);
		const bool collapsedCaretSelection = roundTripBodySelection(L"body-source-caret", L"CARET_UNICODE", L"CARET_UNICODE", L"", true);
		selectBodyRange(L"body-source-unicode", L"UNICODE_BEGIN", L"UNICODE_END", false);
		ShowView(SOURCE);
		const bool bodyToSourceTransfersSelection = m_editor_selection_state.BodySource().bodyToSourceTransferred;
		// Exercise a real character message immediately after transferring a
		// selection, then undo it before the remaining round-trip checks.
		const sptr_t inputStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
		const sptr_t inputEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
		const std::string sourceBeforeTyping = FbeScripts::SourceBytes(m_source);
		const bool sourceFocusedAfterSelection = ::GetFocus() == m_source.m_hWnd;
		::SendMessageW(m_source, WM_CHAR, L'X', 1);
		std::string expectedTyping = sourceBeforeTyping;
		if (inputStart >= 0 && inputEnd > inputStart && static_cast<size_t>(inputEnd) <= expectedTyping.size())
			expectedTyping.replace(static_cast<size_t>(inputStart), static_cast<size_t>(inputEnd - inputStart), "X");
		const bool sourceTypingAfterSelection = inputEnd > inputStart && FbeScripts::SourceBytes(m_source) == expectedTyping;
		m_source.SendMessage(SCI_UNDO);
		const bool sourceTypingUndone = FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
		const bool validInputRange = inputStart >= 0 && inputEnd > inputStart && static_cast<size_t>(inputEnd) <= sourceBeforeTyping.size();
		std::string expectedDeleted = sourceBeforeTyping;
		if (validInputRange) expectedDeleted.erase(static_cast<size_t>(inputStart), static_cast<size_t>(inputEnd - inputStart));
		m_source.SendMessage(SCI_SETSEL, inputStart, inputEnd);
		::SendMessageW(m_source, WM_KEYDOWN, VK_BACK, 1);
		const bool sourceBackspace = validInputRange && FbeScripts::SourceBytes(m_source) == expectedDeleted;
		m_source.SendMessage(SCI_UNDO);
		const bool sourceBackspaceUndo = FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
		m_source.SendMessage(SCI_SETSEL, inputStart, inputEnd);
		::SendMessageW(m_source, WM_KEYDOWN, VK_DELETE, 1);
		const bool sourceDelete = validInputRange && FbeScripts::SourceBytes(m_source) == expectedDeleted;
		m_source.SendMessage(SCI_UNDO);
		const bool sourceDeleteUndo = FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
		m_source.SendMessage(SCI_REDO);
		const bool sourceDeleteRedo = FbeScripts::SourceBytes(m_source) == expectedDeleted;
		m_source.SendMessage(SCI_UNDO);
		const bool sourceDeleteRestored = FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
		m_source.SendMessage(SCI_SETSEL, inputStart, inputEnd);
		::SendMessageW(m_source, WM_KEYDOWN, VK_LEFT, 1);
		const bool sourceArrowCollapsesSelection = validInputRange && m_source.SendMessage(SCI_GETSELECTIONSTART) == inputStart &&
			m_source.SendMessage(SCI_GETSELECTIONEND) == inputStart && FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
		wchar_t clipboardTest[4] = {};
		const bool exerciseClipboard = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_CLIPBOARD", clipboardTest, _countof(clipboardTest)) == 1 && clipboardTest[0] == L'1';
		bool sourceCopyPaste = true, sourceCopyPasteUndo = true, sourceCopyPasteRedo = true;
		if (exerciseClipboard && validInputRange) {
			m_source.SendMessage(SCI_SETSEL, inputStart, inputEnd);
			::SendMessageW(m_source, WM_COPY, 0, 0);
			m_source.SendMessage(SCI_SETSEL, inputEnd, inputEnd);
			::SendMessageW(m_source, WM_PASTE, 0, 0);
			std::string expectedPaste = sourceBeforeTyping;
			expectedPaste.insert(static_cast<size_t>(inputEnd), sourceBeforeTyping.substr(static_cast<size_t>(inputStart), static_cast<size_t>(inputEnd - inputStart)));
			sourceCopyPaste = FbeScripts::SourceBytes(m_source) == expectedPaste;
			m_source.SendMessage(SCI_UNDO);
			sourceCopyPasteUndo = FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
			m_source.SendMessage(SCI_REDO);
			sourceCopyPasteRedo = FbeScripts::SourceBytes(m_source) == expectedPaste;
			m_source.SendMessage(SCI_UNDO);
			sourceCopyPasteUndo = sourceCopyPasteUndo && FbeScripts::SourceBytes(m_source) == sourceBeforeTyping;
		} else if (exerciseClipboard) sourceCopyPaste = false;
		m_source.SendMessage(SCI_SETSEL, inputStart, inputEnd);
		// Preserve the slow fallback when a target is hidden by folding. An
		// already visible target must not require expanding the document.
		m_source.SendMessage(SCI_COLOURISE, 0, -1);
		const sptr_t foldSelectionStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
		const sptr_t foldSelectionEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
		const int foldTarget = static_cast<int>(m_source.SendMessage(SCI_LINEFROMPOSITION, foldSelectionStart));
		int foldParent = static_cast<int>(m_source.SendMessage(SCI_GETFOLDPARENT, foldTarget));
		// A portable profile may disable the XML lexer. Construct the same
		// native fold state explicitly so the fallback test has a hidden line.
		if (foldParent < 0 && foldTarget > 0) {
			foldParent = foldTarget - 1;
			m_source.SendMessage(SCI_SETFOLDLEVEL, foldParent, SC_FOLDLEVELBASE | SC_FOLDLEVELHEADERFLAG);
			m_source.SendMessage(SCI_SETFOLDLEVEL, foldTarget, SC_FOLDLEVELBASE + 1);
		}
		if (foldParent >= 0) {
			m_source.SendMessage(SCI_SETFOLDEXPANDED, foldParent, 0);
			m_source.SendMessage(SCI_HIDELINES, foldParent + 1, foldTarget);
		}
		const bool targetWasFolded = foldParent >= 0 && !m_source.SendMessage(SCI_GETLINEVISIBLE, foldTarget);
		// Re-present the cached Source selection through the production host,
		// keeping text and fold state intact rather than reloading the buffer.
		ShowView(SOURCE);
		const sptr_t foldRestoredStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
		const sptr_t foldRestoredEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
		const bool foldedSelectionRestored = targetWasFolded &&
			m_source.SendMessage(SCI_GETLINEVISIBLE, foldTarget) && m_source.SendMessage(SCI_GETFOLDEXPANDED, foldParent) &&
			foldRestoredStart == foldSelectionStart && foldRestoredEnd == foldSelectionEnd;

		ShowView(DESC);
		ShowView(SOURCE);
		const bool descriptionToSourceSkipsSelection = IsSourceActive() &&
			!m_editor_selection_state.BodySource().bodyToSourceTransferred;
		ShowView(SOURCE);
		const bool sourceActive = IsSourceActive();
		const sptr_t initialLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> initialSource(static_cast<size_t>(initialLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, initialLength + 1, reinterpret_cast<LPARAM>(initialSource.data()));
		const char* const originalMarker = "BODY_SOURCE_ORIGINAL";
		const bool sourceCurrent = strstr(initialSource.data(), originalMarker) != NULL;
		ShowView(BODY);
		const bool bodyWithoutChange = !IsSourceActive() && m_doc == originalDocument && m_doc->m_body.Document() != NULL;
		ShowView(SOURCE);
		char* marker = strstr(initialSource.data(), originalMarker);
		const bool markerFound = marker != NULL;
		const std::string sourceBeforeEdit = FbeScripts::SourceBytes(m_source);
		if(markerFound)
		{
			const sptr_t position = static_cast<sptr_t>(marker - initialSource.data());
			m_source.SendMessage(SCI_SETSEL, position, position + strlen(originalMarker));
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("BODY_SOURCE_EDITED"));
		}
		bool allocationFailurePreservedSource = false;
		bool allocationFailurePreservedHistory = false;
		bool allocationFailureRebuiltSnapshot = false;
		if (markerFound && IsSourceActive())
		{
			const std::string edited = FbeScripts::SourceBytes(m_source);
			const sptr_t editStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
			const sptr_t editEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
			const MSHTML::IHTMLDocument2Ptr html(m_doc->m_body.Document());
			const MSHTML::IHTMLElementPtr body(html->all->item(L"fbw_body"));
			const _bstr_t before(body->innerHTML);
			MSHTML::IHTMLWindow2Ptr window(html->parentWindow);
			const HRESULT injected = window->execScript(
				L"var sourceFailureSavedLoader = LoadFromDOM;"
				L"LoadFromDOM = function() { TraceScript('J590', 'operation=test body allocation');"
				L"throw { number: -2147024882, message: 'Out of memory' }; };",
				L"JScript");
			const bool rejected = SUCCEEDED(injected) && !SourceToHTML();
			const HRESULT restored = window->execScript(
				L"if (typeof sourceFailureSavedLoader == 'function') LoadFromDOM = sourceFailureSavedLoader;"
				L"sourceFailureSavedLoader = null;", L"JScript");
			allocationFailurePreservedSource = rejected && SUCCEEDED(restored) && IsSourceActive() &&
				m_doc == originalDocument && m_source.SendMessage(SCI_GETMODIFY) &&
				m_source.SendMessage(SCI_GETSELECTIONSTART) == editStart &&
				m_source.SendMessage(SCI_GETSELECTIONEND) == editEnd &&
				FbeScripts::SourceBytes(m_source) == edited && before == _bstr_t(body->innerHTML);
			m_source.SendMessage(SCI_UNDO);
			const bool undoRestored = FbeScripts::SourceBytes(m_source) == sourceBeforeEdit;
			const bool wasDirty = m_doc->DocChanged();
			allocationFailureRebuiltSnapshot = rejected && undoRestored &&
				!m_source.SendMessage(SCI_GETMODIFY) && !m_source_view_session.DiagnosticSelectionSnapshot() &&
				SourceToHTML() && m_source_view_session.DiagnosticSelectionSnapshot() &&
				m_doc->DocChanged() == wasDirty && before == _bstr_t(body->innerHTML);
			m_source.SendMessage(SCI_REDO);
			allocationFailurePreservedHistory = undoRestored && FbeScripts::SourceBytes(m_source) == edited;
		}
		const size_t editedMarker = FbeScripts::SourceBytes(m_source).find("BODY_SOURCE_EDITED");
		if (editedMarker != std::string::npos) {
			const auto selectionBegin = static_cast<sptr_t>(editedMarker + strlen("BODY_"));
			m_source.SendMessage(SCI_SETSEL, selectionBegin, selectionBegin + strlen("SOURCE"));
		}
		bool selectionIndexFaultsConsumed = false;
		bool selectionIndexCommitPreserved = false;
		bool selectionIndexFallback = false;
		bool selectionIndexHistoryPreserved = false;
		bool selectionIndexRetry = false;
		if (editedMarker != std::string::npos && IsSourceActive()) {
			const std::string edited = FbeScripts::SourceBytes(m_source);
			const sptr_t editStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
			const sptr_t editEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
			const bool modifiedBefore = m_source.SendMessage(SCI_GETMODIFY) != 0;
			const bool canUndoBefore = m_source.SendMessage(SCI_CANUNDO) != 0;
			const bool canRedoBefore = m_source.SendMessage(SCI_CANREDO) != 0;
			const auto bodyText = [&]() -> CString {
				const MSHTML::IHTMLDocument2Ptr html(m_doc->m_body.Document());
				const MSHTML::IHTMLElementPtr body(html ? html->all->item(L"fbw_body") : nullptr);
				return body ? CString(static_cast<LPCWSTR>(body->innerText)) : CString();
			};
			const CString beforeBody = bodyText();
			const bool beforeHasOriginal = beforeBody.Find(L"BODY_SOURCE_ORIGINAL") >= 0 && beforeBody.Find(L"BODY_SOURCE_EDITED") < 0;
			const wchar_t* const preFault = L"FBE_NEXT_TEST_SOURCE_SELECTION_OOM_PRE";
			const wchar_t* const postFault = L"FBE_NEXT_TEST_SOURCE_SELECTION_OOM_POST";
			const bool preArmed = ::SetEnvironmentVariableW(preFault, L"1") != FALSE;
			const bool postArmed = ::SetEnvironmentVariableW(postFault, L"1") != FALSE;
			bool synchronized = false;
			try { if (preArmed && postArmed) synchronized = SourceToHTML(); }
			catch (const std::bad_alloc&) {} // A regression must produce a negative report, not lose the oracle.
			selectionIndexFaultsConsumed = preArmed && postArmed &&
				!::GetEnvironmentVariableW(preFault, nullptr, 0) && !::GetEnvironmentVariableW(postFault, nullptr, 0);
			::SetEnvironmentVariableW(preFault, nullptr);
			::SetEnvironmentVariableW(postFault, nullptr);
			const CString afterBody = bodyText();
			const int changedMarker = afterBody.Find(L"BODY_SOURCE_EDITED");
			const auto checkpoint = m_doc->CaptureUndoSavepoints();
			selectionIndexCommitPreserved = synchronized && beforeHasOriginal && IsSourceActive() && m_doc == originalDocument &&
				m_source_view_session.LastApplyResult().result == SourceTransitionResult::Success &&
				m_source_view_session.DocumentChanged() && m_doc->DocChanged() && m_source_view_session.DiagnosticSelectionSnapshot() &&
				changedMarker >= 0 && afterBody.Find(L"BODY_SOURCE_EDITED", changedMarker + 1) < 0 && afterBody.Find(L"BODY_SOURCE_ORIGINAL") < 0 &&
				checkpoint.hasRecovery && checkpoint.recoveryClean && wcsstr(static_cast<LPCWSTR>(checkpoint.recoveryHtml), L"BODY_SOURCE_EDITED") != nullptr;
			selectionIndexFallback = synchronized && selectionIndexFaultsConsumed && !m_editor_selection_state.BodyRange() &&
				!m_editor_selection_state.BodySource().sourceToBodyTransferred && !m_editor_selection_state.BodySource().sourceToBodyApproximate &&
				!m_editor_selection_state.BodySource().bodyToSourceTransferred;
			selectionIndexHistoryPreserved = modifiedBefore && canUndoBefore && FbeScripts::SourceBytes(m_source) == edited &&
				m_source.SendMessage(SCI_GETMODIFY) != 0 && (m_source.SendMessage(SCI_CANUNDO) != 0) == canUndoBefore &&
				(m_source.SendMessage(SCI_CANREDO) != 0) == canRedoBefore &&
				m_source.SendMessage(SCI_GETSELECTIONSTART) == editStart && m_source.SendMessage(SCI_GETSELECTIONEND) == editEnd;
			m_source.SendMessage(SCI_UNDO);
			const bool undoRestored = FbeScripts::SourceBytes(m_source) == sourceBeforeEdit && m_source.SendMessage(SCI_CANREDO);
			m_source.SendMessage(SCI_REDO);
			selectionIndexHistoryPreserved = selectionIndexHistoryPreserved && undoRestored && FbeScripts::SourceBytes(m_source) == edited && m_source.SendMessage(SCI_GETMODIFY);
			// Retry with the precise range, using the normal production path after both one-shot faults.
			m_source.SendMessage(SCI_SETSEL, editStart, editEnd);
			const bool retried = SourceToHTML();
			selectionIndexRetry = retried && IsSourceActive() && m_doc == originalDocument && m_doc->DocChanged() &&
				FbeScripts::SourceBytes(m_source) == edited && bodyText() == afterBody &&
				m_editor_selection_state.BodySource().sourceToBodyTransferred && m_editor_selection_state.BodyRange() &&
				U::scmp(m_editor_selection_state.BodyRange()->text, L"SOURCE") == 0 &&
				m_source.SendMessage(SCI_GETSELECTIONSTART) == editStart && m_source.SendMessage(SCI_GETSELECTIONEND) == editEnd;
		}
		ShowView(BODY);
		const bool validEditApplied = markerFound && !IsSourceActive() && m_doc == originalDocument && m_doc->m_body.Document() != NULL;
		bool editedRangeRestored = false;
		if (validEditApplied && editedMarker != std::string::npos) {
			MSHTML::IHTMLTxtRangePtr editedRange(m_doc->m_body.Document()->selection->createRange());
			editedRangeRestored = m_editor_selection_state.BodySource().sourceToBodyTransferred &&
				editedRange && U::scmp(editedRange->text, L"SOURCE") == 0;
		}
		ShowView(SOURCE);
		const sptr_t editedLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> editedSource(static_cast<size_t>(editedLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, editedLength + 1, reinterpret_cast<LPARAM>(editedSource.data()));
		const bool editedSourceCurrent = strstr(editedSource.data(), "BODY_SOURCE_EDITED") != NULL;
		const auto sourceCheckpoint = m_doc->CaptureUndoSavepoints();
		const bool sourceCheckpointCurrent = sourceCheckpoint.hasRecovery && sourceCheckpoint.recoveryClean &&
			wcsstr(static_cast<LPCWSTR>(sourceCheckpoint.recoveryHtml), L"BODY_SOURCE_EDITED") != nullptr;
		m_doc->MarkDocCPIfChanged();
		const auto unchangedCheckpoint = m_doc->CaptureUndoSavepoints();
		const bool checkpointReused = unchangedCheckpoint.hasRecovery && unchangedCheckpoint.recoveryClean &&
			static_cast<LPCWSTR>(unchangedCheckpoint.recoveryHtml) == static_cast<LPCWSTR>(sourceCheckpoint.recoveryHtml);
		m_doc->MarkDocCPIfChanged(true);
		const auto forcedCheckpoint = m_doc->CaptureUndoSavepoints();
		const bool checkpointForced = forcedCheckpoint.hasRecovery && forcedCheckpoint.recoveryClean &&
			forcedCheckpoint.recoveryHtml == unchangedCheckpoint.recoveryHtml &&
			static_cast<LPCWSTR>(forcedCheckpoint.recoveryHtml) != static_cast<LPCWSTR>(unchangedCheckpoint.recoveryHtml);
		m_doc->MarkSavePoint();
		const auto sharedCheckpoint = m_doc->CaptureUndoSavepoints();
		const bool checkpointShared = sharedCheckpoint.hasSaved && sharedCheckpoint.hasRecovery &&
			sharedCheckpoint.clean && sharedCheckpoint.recoveryClean &&
			static_cast<LPCWSTR>(sharedCheckpoint.savedHtml) == static_cast<LPCWSTR>(sharedCheckpoint.recoveryHtml);
		bool cycles = true;
		for(int cycle = 0; cycle < 3; ++cycle) { ShowView(BODY); cycles = cycles && !IsSourceActive(); ShowView(SOURCE); cycles = cycles && IsSourceActive(); }
		ShowView(BODY);
		MSHTML::IHTMLDocument2Ptr checkpointDocument(m_doc->m_body.Document());
		MSHTML::IHTMLElementPtr editable(checkpointDocument->all->item(L"fbw_body"));
		MSHTML::IHTMLElementCollectionPtr paragraphs(MSHTML::IHTMLElement2Ptr(editable)->getElementsByTagName(L"P"));
		MSHTML::IHTMLElementPtr lastParagraph(paragraphs->item(paragraphs->length - 1));
		MSHTML::IHTMLTxtRangePtr editRange(MSHTML::IHTMLBodyElementPtr(checkpointDocument->body)->createTextRange());
		editRange->moveToElementText(lastParagraph); editRange->collapse(VARIANT_FALSE); editRange->pasteHTML(L" checkpoint body edit");
		ShowView(SOURCE);
		const auto bodyCheckpoint = m_doc->CaptureUndoSavepoints();
		const bool bodyCheckpointCurrent = bodyCheckpoint.hasRecovery && bodyCheckpoint.recoveryClean &&
			wcsstr(static_cast<LPCWSTR>(bodyCheckpoint.recoveryHtml), L"checkpoint body edit") != nullptr && bodyCheckpoint.recoveryHtml != unchangedCheckpoint.recoveryHtml;
		const sptr_t preservedSelectionStart = m_source.SendMessage(SCI_GETSELECTIONSTART);
		const sptr_t preservedSelectionEnd = m_source.SendMessage(SCI_GETSELECTIONEND);
		m_source.SendMessage(SCI_SELECTALL);
		m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("<FictionBook><broken>"));
		const bool invalidRejected = !SourceToHTML();
		const bool invalidPreserved = invalidRejected && IsSourceActive() && m_doc == originalDocument &&
			m_source.SendMessage(SCI_GETLENGTH) > 0 && m_source.SendMessage(SCI_GETSELECTIONSTART) >= 0 && m_source.SendMessage(SCI_GETSELECTIONEND) >= 0;
		CStringA report;
		report.Format("source_active=%d\nsource_current=%d\nbody_without_change=%d\nvalid_edit=%d\nedited_source=%d\ncycles=%d\ninvalid_rejected=%d\ninvalid_preserved=%d\nselection_saved=%d\ntitle_selection=%d\ntitle_caret_selection=%d\nannotation_selection=%d\nunicode_inline_selection=%d\ninline_selection=%d\nrepeated_text_selection=%d\ntag_boundary_selection=%d\nparagraph_pair_selection=%d\nnested_section_selection=%d\ncollapsed_caret_selection=%d\nbody_to_source_selection=%d\ndescription_to_source_no_selection=%d\nselection_diagnostics=%s\n", sourceActive, sourceCurrent, bodyWithoutChange, validEditApplied, editedSourceCurrent, cycles, invalidRejected, invalidPreserved, preservedSelectionStart >= 0 && preservedSelectionEnd >= 0, titleSelection, titleCaretSelection, annotationSelection, unicodeInlineSelection, inlineSelection, repeatedTextSelection, tagBoundarySelection, paragraphPairSelection, nestedSectionSelection, collapsedCaretSelection, bodyToSourceTransfersSelection, descriptionToSourceSkipsSelection, static_cast<LPCSTR>(selectionRoundTripDiagnostics));
		report.AppendFormat("source_checkpoint_current=%d\ncheckpoint_reused=%d\ncheckpoint_forced=%d\nbody_checkpoint_current=%d\n", sourceCheckpointCurrent, checkpointReused, checkpointForced, bodyCheckpointCurrent);
		report.AppendFormat("allocation_failure_preserved_source=%d\nallocation_failure_preserved_history=%d\n",
			allocationFailurePreservedSource, allocationFailurePreservedHistory);
		report.AppendFormat("allocation_failure_rebuilt_snapshot=%d\n", allocationFailureRebuiltSnapshot);
		report.AppendFormat("selection_index_faults_consumed=%d\nselection_index_commit_preserved=%d\nselection_index_fallback=%d\nselection_index_history_preserved=%d\nselection_index_retry=%d\n", selectionIndexFaultsConsumed, selectionIndexCommitPreserved, selectionIndexFallback, selectionIndexHistoryPreserved, selectionIndexRetry);
		report.AppendFormat("edited_range_restored=%d\n", editedRangeRestored);
		report.AppendFormat("checkpoint_shared=%d\n", checkpointShared);
		report.AppendFormat("presentation_version_changed=%d\nrepeated_snapshot_reused=%d\nmoved_source_selection=%d\nsource_selection_after_synchronization=%d\n", presentationVersionChanged, repeatedSnapshotReused, movedSourceSelection, sourceSelectionAfterSynchronization);
		report.AppendFormat("body_browser_fits=%d\nfolded_selection_restored=%d\n", bodyBrowserFits ? 1 : 0, foldedSelectionRestored ? 1 : 0);
		report.AppendFormat("source_focus_after_selection=%d\nsource_typing_after_selection=%d\nsource_typing_undo=%d\n", sourceFocusedAfterSelection, sourceTypingAfterSelection, sourceTypingUndone);
		report.AppendFormat("source_backspace=%d\nsource_backspace_undo=%d\nsource_delete=%d\nsource_delete_undo=%d\nsource_delete_redo=%d\nsource_delete_restored=%d\nsource_arrow_collapse=%d\n", sourceBackspace, sourceBackspaceUndo, sourceDelete, sourceDeleteUndo, sourceDeleteRedo, sourceDeleteRestored, sourceArrowCollapsesSelection);
		report.AppendFormat("source_clipboard_exercised=%d\nsource_copy_paste=%d\nsource_copy_paste_undo=%d\nsource_copy_paste_redo=%d\n", exerciseClipboard, sourceCopyPaste, sourceCopyPasteUndo, sourceCopyPasteRedo);
		report.AppendFormat("fold_setup=%d/%d/%d;selection=%Id/%Id->%Id/%Id\n", foldParent, foldTarget, targetWasFolded ? 1 : 0, foldSelectionStart, foldSelectionEnd, foldRestoredStart, foldRestoredEnd);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(sourceActive && sourceCurrent && bodyWithoutChange && validEditApplied && editedSourceCurrent && cycles && invalidRejected && invalidPreserved && titleSelection && titleCaretSelection && annotationSelection && unicodeInlineSelection && inlineSelection && repeatedTextSelection && tagBoundarySelection && paragraphPairSelection && nestedSectionSelection && collapsedCaretSelection && bodyToSourceTransfersSelection && descriptionToSourceSkipsSelection && sourceCheckpointCurrent && checkpointReused && checkpointForced && bodyCheckpointCurrent && bodyBrowserFits && foldedSelectionRestored && sourceFocusedAfterSelection && sourceTypingAfterSelection && sourceTypingUndone && sourceBackspace && sourceBackspaceUndo && sourceDelete && sourceDeleteUndo && sourceDeleteRedo && sourceDeleteRestored && sourceArrowCollapsesSelection && sourceCopyPaste && sourceCopyPasteUndo && sourceCopyPasteRedo
			&& allocationFailurePreservedSource && allocationFailurePreservedHistory && allocationFailureRebuiltSnapshot
			&& selectionIndexFaultsConsumed && selectionIndexCommitPreserved && selectionIndexFallback && selectionIndexHistoryPreserved && selectionIndexRetry
			&& editedRangeRestored && checkpointShared && repeatedSnapshotReused && movedSourceSelection && sourceSelectionAfterSynchronization ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"source-xml-declaration-encoding-runtime"))
	{
		wchar_t requestedEncoding[32] = {};
		const DWORD requestedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TARGET_ENCODING", requestedEncoding, _countof(requestedEncoding));
		const CString targetEncoding(requestedLength && requestedLength < _countof(requestedEncoding) ? requestedEncoding : L"");
		// The regression exercises the normal "keep opened encoding" path, not a
		// user's optional default-save-encoding override.
		_Settings.SetKeepEncoding(true);
		ShowView(SOURCE);
		const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
		const char* const encodingPrefix = "encoding=\"";
		char* const encodingStart = strstr(source.data(), encodingPrefix);
		char* const valueStart = encodingStart ? encodingStart + strlen(encodingPrefix) : NULL;
		char* const valueEnd = valueStart ? strchr(valueStart, '\"') : NULL;
		const CStringA targetUtf8(CW2A(targetEncoding, CP_UTF8));
		const bool sourceEdited = valueStart != NULL && valueEnd != NULL && !targetEncoding.IsEmpty();
		if (sourceEdited)
		{
			const sptr_t start = static_cast<sptr_t>(valueStart - source.data());
			const sptr_t end = static_cast<sptr_t>(valueEnd - source.data());
			m_source.SendMessage(SCI_SETSEL, start, end);
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(targetUtf8.GetString()));
		}
		ShowView(BODY);
		const bool sourceApplied = sourceEdited && !IsSourceActive() &&
			m_doc->m_encoding.CompareNoCase(targetEncoding) == 0;
		DocumentSaveController saveController;
		const DocumentSaveResult saveResult = sourceApplied
			? saveController.SaveCurrent(*m_doc, m_document_session, m_document_session.Location())
			: DocumentSaveResult();
		const bool saved = saveResult.Succeeded();
		if(saved) CommitSuccessfulSave();
		CStringA report;
		report.Format("source_edited=%d\nbody=%d\nsaved=%d\n", sourceEdited, sourceApplied, saved);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(sourceApplied && saved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"source-xml-declaration-reopen-runtime"))
	{
		wchar_t requestedEncoding[32] = {};
		const DWORD requestedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TARGET_ENCODING", requestedEncoding, _countof(requestedEncoding));
		const CString targetEncoding(requestedLength && requestedLength < _countof(requestedEncoding) ? requestedEncoding : L"");
		_Settings.SetKeepEncoding(true);
		ShowView(SOURCE);
		const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
		const CStringA targetUtf8(CW2A(targetEncoding, CP_UTF8));
		CStringA expectedDeclaration;
		expectedDeclaration.Format("encoding=\"%s\"", static_cast<LPCSTR>(targetUtf8));
		const bool reopened = m_doc->m_body.Document() != NULL && m_doc->m_encoding.CompareNoCase(targetEncoding) == 0;
		const bool sourceDeclaration = reopened && IsSourceActive() && strstr(source.data(), expectedDeclaration) != NULL;
		CStringA report;
		report.Format("reopened=%d\nsource_declaration=%d\n", reopened, sourceDeclaration);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(reopened && sourceDeclaration ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"caret-design-runtime"))
	{
		ShowView(BODY);
		m_doc->m_body.SetFocus();
		MSHTML::IHTMLDocument3Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLElementPtr body = document ? document->getElementById(L"fbw_body") : NULL;
		MSHTML::IHTMLDocument2Ptr initialDocument(m_doc->m_body.Document());
		MSHTML::IHTMLBodyElementPtr initialBody(initialDocument ? initialDocument->body : NULL);
		MSHTML::IHTMLTxtRangePtr initialRange(initialBody ? initialBody->createTextRange() : NULL);
		if (initialRange && body) {
			initialRange->moveToElementText(body);
			initialRange->collapse(VARIANT_TRUE);
			initialRange->move(L"character", 1);
			initialRange->select();
		}
		const bool selectionPrepared = initialRange && initialRange->compareEndPoints(L"StartToEnd", initialRange) == 0;
		const _bstr_t before = body ? body->outerHTML : _bstr_t();
		MSHTML::IDisplayServicesPtr display(m_doc->m_body.Document());
		MSHTML::IHTMLCaretPtr caret;
		if(display) display->GetCaret(&caret);
		if(caret) caret->Show(0);
		MSHTML::tagPOINT beforePoint = {}, afterPoint = {};
		const bool located = caret && SUCCEEDED(caret->GetLocation(&beforePoint, true));
		BOOL handled = FALSE;
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const HWND marker = ::FindWindowExW(NULL, NULL, L"FBE.Next.CaretMarker", NULL);
		const bool shown = marker != NULL;
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool reused = marker != NULL && m_caret_marker == marker &&
			::FindWindowExW(NULL, marker, L"FBE.Next.CaretMarker", NULL) == NULL;
		const bool unchanged = body && before == _bstr_t(body->outerHTML) && located &&
			SUCCEEDED(caret->GetLocation(&afterPoint, true)) &&
			beforePoint.x == afterPoint.x && beforePoint.y == afterPoint.y;
		::Sleep(1250);
		MSG pending = {};
		while(::PeekMessageW(&pending, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&pending); ::DispatchMessageW(&pending); }
		const bool removed = ::FindWindowExW(NULL, NULL, L"FBE.Next.CaretMarker", NULL) == NULL;
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool shownBeforeFocus = m_caret_marker != NULL;
		const HWND focusedWindow = ::GetFocus();
		if(focusedWindow) ::SendMessage(focusedWindow, WM_KILLFOCUS, 0, 0);
		const bool focusRemoved = shownBeforeFocus && m_caret_marker == NULL;
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool shownBeforeScroll = m_caret_marker != NULL;
		::SendMessage(m_hWnd, AU::WM_BODY_SCROLL, 0, 0);
		const bool scrollRemoved = shownBeforeScroll && m_caret_marker == NULL;
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool shownBeforeActivation = m_caret_marker != NULL;
		BOOL activationHandled = FALSE;
		OnCaretMarkerActivation(WM_ACTIVATEAPP, FALSE, 0, activationHandled);
		const bool activationRemoved = shownBeforeActivation && m_caret_marker == NULL;
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool shownBeforeSwitch = m_caret_marker != NULL;
		ShowView(SOURCE);
		const bool switchRemoved = shownBeforeSwitch && m_caret_marker == NULL;
		m_source.SetFocus();
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool sourceIgnored = ::FindWindowExW(NULL, NULL, L"FBE.Next.CaretMarker", NULL) == NULL;
		const bool sourceUnmodified = m_source.SendMessage(SCI_GETMODIFY) == 0;
		ShowView(BODY);
		::SetForegroundWindow(m_hWnd);
		m_doc->m_body.SetFocus();
		const bool focusRestored = ::GetFocus() == m_view.GetActiveWnd() ||
			::IsChild(m_view.GetActiveWnd(), ::GetFocus());
		// MSHTML restores caret geometry asynchronously after the view switch.
		// Wait for the actual feature preconditions without forcing caret visibility.
		bool returnCaretReady = false;
		const auto caretDeadline = ::GetTickCount64() + 2000;
		do {
			MSG message = {};
			while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); }
			MSHTML::IDisplayServicesPtr returnedDisplay(m_doc->m_body.Document());
			MSHTML::IHTMLCaretPtr returnedCaret;
			long visible = 0; MSHTML::tagPOINT location = {};
			if (returnedDisplay) returnedDisplay->GetCaret(&returnedCaret);
			returnCaretReady = ::GetForegroundWindow() == m_hWnd && returnedCaret &&
				SUCCEEDED(returnedCaret->IsVisible(&visible)) && visible != 0 &&
				SUCCEEDED(returnedCaret->GetLocation(&location, true));
			if (!returnCaretReady) ::MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
		} while (!returnCaretReady && ::GetTickCount64() < caretDeadline);
		OnViewShowTextCaret(0, ID_VIEW_SHOW_TEXT_CARET, NULL, handled);
		const bool shownAfterReturn = ::FindWindowExW(NULL, NULL, L"FBE.Next.CaretMarker", NULL) != NULL;
		CStringA report;
		report.Format("located=%d\nshown=%d\nreused=%d\nunchanged=%d\nremoved=%d\nfocus_removed=%d\nscroll_removed=%d\nactivation_removed=%d\nswitch_removed=%d\nsource_ignored=%d\nfocus_restored=%d\nshown_after_return=%d\n",
			located, shown, reused, unchanged, removed, focusRemoved, scrollRemoved, activationRemoved, switchRemoved,
			sourceIgnored, focusRestored, shownAfterReturn);
		report.AppendFormat("selection_prepared=%d\nsource_unmodified=%d\nreturn_caret_ready=%d\n", selectionPrepared, sourceUnmodified, returnCaretReady);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(selectionPrepared && sourceUnmodified && returnCaretReady && located && shown && reused && unchanged && removed && focusRemoved && scrollRemoved &&
			activationRemoved && switchRemoved && sourceIgnored && focusRestored && shownAfterReturn ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"settings-residual-runtime"))
	{
		SendMessage(WM_COMMAND, MAKEWPARAM(ID_TOOLS_OPTIONS, 0), 0);
		const int result = static_cast<int>(reinterpret_cast<INT_PTR>(::GetPropW(m_hWnd, L"FBE_SETTINGS_RESIDUAL_RESULT")));
		::RemovePropW(m_hWnd, L"FBE_SETTINGS_RESIDUAL_RESULT");
		CStringA report;
		report.Format("single_error=%d\nnbsp_rollback=%d\nnbsp_retry=%d\nnbsp_tooltip=%d\n", !!(result & 1), !!(result & 2), !!(result & 4), !!(result & 8));
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(result == 15 ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"spell-dialog-layout-runtime"))
	{
		struct SpellLocale { DWORD language; LPCWSTR name; LPCWSTR ignoreAll; };
		const SpellLocale locales[] = {
			{ FBE_INTERFACE_LANGUAGE_RUSSIAN, L"ru-RU", L"Пропустить все" },
			{ FBE_INTERFACE_LANGUAGE_ENGLISH, L"en-US", L"Ignore all" },
			{ FBE_INTERFACE_LANGUAGE_GERMAN, L"de-DE", L"Alle ignorieren" },
			{ FBE_INTERFACE_LANGUAGE_UKRAINIAN, L"uk-UA", L"Пропустити все" }
		};
		const DWORD originalLanguage = _Settings.GetInterfaceLanguageID();
		const RECT originalDialogRect = dialogRect;
		dialogRect.left = -30000; dialogRect.top = -30000;
		CSpeller fallbackSpeller(U::GetProgDir() + L"Dict\\");
		CStringA report;
		bool passed = true;
		for(const SpellLocale& locale : locales)
		{
			_Settings.SetInterfaceLanguage(locale.language);
			FbePublishRuntimeLocaleName(locale.name); FbeResetRuntimeLocalization();
			CSpellDialog dialog(m_Speller ? m_Speller : &fallbackSpeller);
			const HWND window = dialog.ShowDialog(m_hWnd);
			bool valid = window != NULL;
			bool localized = false, textFits = true, geometry = false, workArea = false;
			CStringA clipped;
			if(valid)
			{
				wchar_t caption[128] = {};
				::GetDlgItemTextW(window, IDC_SPELL_IGNOREALL, caption, _countof(caption));
				localized = wcscmp(caption, locale.ignoreAll) == 0;
				auto bounds = [window](int id) {
					RECT result = {};
					::GetWindowRect(::GetDlgItem(window, id), &result);
					return result;
				};
				auto fits = [window, &bounds](int id) {
					HWND control = ::GetDlgItem(window, id);
					wchar_t text[512] = {};
					::GetWindowTextW(control, text, _countof(text));
					HDC dc = ::GetDC(control);
					if(!dc) return false;
					HFONT font = reinterpret_cast<HFONT>(::SendMessage(control, WM_GETFONT, 0, 0));
					HFONT previous = font ? static_cast<HFONT>(::SelectObject(dc, font)) : NULL;
					RECT measured = { 0, 0, 10000, 0 };
					::DrawTextW(dc, text, -1, &measured, DT_CALCRECT | DT_SINGLELINE);
					if(previous) ::SelectObject(dc, previous);
					::ReleaseDC(control, dc);
					const RECT actual = bounds(id);
					return measured.right - measured.left + 4 <= actual.right - actual.left;
				};
				for(int id : { IDC_SPELL_NOT_IN_DICTIONARY, IDC_SPELL_CHANGE_TO, IDC_SPELL_SUGGESTIONS,
					IDC_SPELL_IGNORE, IDC_SPELL_IGNOREALL, IDC_SPELL_CHANGE, IDC_SPELL_CHANGEALL,
					IDC_SPELL_ADD, IDC_SPELL_SUGGEST, IDC_SPELL_UNDO, IDCANCEL })
					if(!fits(id)) { textFits = false; clipped.AppendFormat("%d,", id); }
				const RECT list = bounds(IDC_SPELL_SUGG_LIST);
				const RECT first = bounds(IDC_SPELL_IGNORE);
				const RECT second = bounds(IDC_SPELL_IGNOREALL);
				const RECT dialogBounds = [&]() { RECT result = {}; ::GetWindowRect(window, &result); return result; }();
				MONITORINFO monitor = { sizeof(monitor) };
				geometry = list.right <= first.left && first.right <= second.left;
				workArea = ::GetMonitorInfoW(::MonitorFromRect(&dialogBounds, MONITOR_DEFAULTTONEAREST), &monitor) &&
					dialogBounds.left >= monitor.rcWork.left && dialogBounds.top >= monitor.rcWork.top &&
					dialogBounds.right <= monitor.rcWork.right && dialogBounds.bottom <= monitor.rcWork.bottom;
				valid = localized && textFits && geometry && workArea;
				dialog.DestroyWindow();
			}
			report.AppendFormat("%S=%d localized=%d text=%d geometry=%d work=%d clipped=%s\n",
				locale.name, valid, localized, textFits, geometry, workArea, static_cast<LPCSTR>(clipped));
			passed = passed && valid;
		}
		_Settings.SetInterfaceLanguage(originalLanguage);
		dialogRect = originalDialogRect;
		FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName()); FbeResetRuntimeLocalization();
		report.AppendFormat("result=%s\n", passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
#include "RuntimeTestWatchdog.inl"
	if (IsFbeTestScenario(L"diagnostic-startup-runtime"))
    {
        bool unread=false, completed=false; unsigned int heartbeat=0;
        const ULONGLONG start=::GetTickCount64();
        do {
            completed=m_diagnostic_crash_discovery.Poll(unread);
            MSG message={}; while(::PeekMessage(&message,NULL,0,0,PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); ++heartbeat; }
            if(!completed) ::Sleep(1);
        } while(!completed && ::GetTickCount64()-start<10000);
        BOOL handled=TRUE; OnTimer(WM_TIMER,DIAGNOSTIC_DISCOVERY_TIMER_ID,0,handled);
        const auto& metrics=m_diagnostic_crash_discovery.Metrics();
        const bool passed=completed && unread && g_hasPreviousDiagnosticCrash && metrics.metadataReads==0 && metrics.crashHeaders==512 &&
            m_diagnostic_crash_discovery.ThreadId()!=::GetCurrentThreadId() && m_diagnostic_crash_discovery.LaunchMilliseconds()<500;
        CStringA report; report.Format("startup_background=%d\ncrash_headers=%llu\nmetadata_reads=%llu\nlaunch_ms=%llu\nscan_ms=%llu\nheartbeat=%u\n",passed,metrics.crashHeaders,metrics.metadataReads,m_diagnostic_crash_discovery.LaunchMilliseconds(),m_diagnostic_crash_discovery.ScanMilliseconds(),heartbeat);
        DWORD written=0; output.Write(report,static_cast<DWORD>(report.GetLength()),&written); output.Flush(); output.Close();
        ::PostQuitMessage(passed ? 0 : 1); return 0;
    }
    if (IsFbeTestScenario(L"diagnostic-crash-retention")) {
        // Controlled real process termination; never reachable without both
        // the batch runtime scenario and FBE_NEXT_TEST_MODE guard.
        StartupTrace::HResult(L"clipboard",L"CP297",E_UNEXPECTED,L"stage=CP314; operation-stage=CP402");
        ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        ::RaiseException(EXCEPTION_ACCESS_VIOLATION,EXCEPTION_NONCONTINUABLE,0,NULL);
        ::PostQuitMessage(1);return 0;
    }
    if (IsFbeTestScenario(L"diagnostic-trace-preference")) {
        wchar_t expected[2]={},toggle[2]={};
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_TRACE_EXPECTED",expected,_countof(expected));
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_TRACE_TOGGLE",toggle,_countof(toggle));
        DiagnosticDialog dialog(m_diagnostic_commands,&m_ui_watchdog);
        const bool passed=dialog.RunTracePreferenceTest(m_hWnd,expected[0]==L'1',toggle[0]==L'1');
        const CStringA report=dialog.TracePreferenceDetails();DWORD written=0;
        output.Write(report,static_cast<DWORD>(report.GetLength()),&written);output.Close();::PostQuitMessage(passed ? 0 : 1);return 0;
    }
	if (IsFbeTestScenario(L"diagnostic-dialog-runtime"))
	{
		DiagnosticDialog dialog(m_diagnostic_commands,&m_ui_watchdog);
		const bool passed=dialog.RunRuntimeTest(m_hWnd);
		CStringA report=passed ? "layout_dpi_theme=1\nresponsive_cancel_close=1\n" : "layout_dpi_theme=0\nresponsive_cancel_close=0\n";
		report+=dialog.RuntimeTestDetails();
		DWORD written=0; output.Write(report,static_cast<DWORD>(report.GetLength()),&written); output.Flush(); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"diagnostic-operations-runtime"))
	{
		bool modes = true;
		for (const auto target : { DESC, SOURCE, BODY, SOURCE, DESC, BODY }) {
			ShowView(target);
			const CString expected = target == BODY ? L"body" : (target == DESC ? L"description" : L"source");
			modes = modes && m_editor_view_state.Current() == target && StartupTrace::ActiveEditorModeName() == expected;
		}
		int line = 0, column = 0;
		const bool validated = m_doc->Validate(line, column);
		const CString filename(m_doc->m_filename), encoding(m_doc->m_encoding);
		const DocumentLocation location = m_document_session.Location();
		const FILE_OP_STATUS saved = SaveFile(true);
		const bool failedSafely = saved == FAIL && CString(m_doc->m_filename) == filename && CString(m_doc->m_encoding) == encoding && m_document_session.Location().storagePath == location.storagePath;
		CStringA report; report.Format("modes=%d\nvalidated=%d\nsave_failed_safely=%d\n", modes, validated, failedSafely);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(modes && validated && failedSafely ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"editor-view-lifecycle-runtime"))
	{
		FB::Doc* const originalDocument = m_doc;
		const bool containerWasShown = (m_view.GetStyle() & WS_VISIBLE) != 0;
		m_view.ShowWindow(SW_HIDE);
		const bool hiddenBodyActive = m_view.GetActiveWnd() == m_doc->m_body;
		m_view.HideActiveWnd();
		const bool noHiddenPaneActive = m_view.GetActiveWnd() == NULL;
		m_view.ActivateWnd(m_doc->m_body);
		const bool hiddenContainer = hiddenBodyActive && noHiddenPaneActive &&
			m_view.GetActiveWnd() == m_doc->m_body && (m_view.GetStyle() & WS_VISIBLE) == 0;
		if (containerWasShown) m_view.ShowWindow(SW_SHOW);
		const bool originalTreePreference = _Settings.ViewDocumentTree();
		BOOL treeCommandHandled = FALSE;
		if (!originalTreePreference) OnViewTree(0, 0, NULL, treeCommandHandled);
		const auto treeShown = [&]() { return (m_document_tree.GetStyle() & WS_VISIBLE) != 0; };
		const bool treeVisibleInitially = treeShown() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
		const auto isBodyHostActive = [&]() { return m_view.GetActiveWnd() == m_doc->m_body; };
		const auto descriptionModeEnabled = [&]()
		{
			MSHTML::IHTMLDocument3Ptr document(m_doc->m_body.Document());
			MSHTML::IHTMLElementPtr description = document ? document->getElementById(L"fbw_desc") : MSHTML::IHTMLElementPtr();
			return description && description->style && U::scmp(description->style->display, L"block") == 0;
		};
		ShowView(DESC);
		const bool bodyToDescription = m_editor_view_state.Current() == DESC && m_editor_view_state.Previous() == BODY && isBodyHostActive() && descriptionModeEnabled();
		const bool treeHiddenInDescription = !treeShown() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_RIGHT && _Settings.ViewDocumentTree();
		ShowView(BODY);
		const bool descriptionToBody = m_editor_view_state.Current() == BODY && m_editor_view_state.Previous() == DESC && isBodyHostActive() && !descriptionModeEnabled();
		const bool treeRestoredInBody = treeShown() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
		ShowView(SOURCE);
		const bool bodyToSource = m_editor_view_state.Current() == SOURCE && IsSourceActive() && m_editor_view_state.Previous() == BODY;
		ShowView(BODY);
		const bool sourceToBody = m_editor_view_state.Current() == BODY && !IsSourceActive() && m_editor_view_state.Previous() == SOURCE && isBodyHostActive();
		ShowView(DESC);
		ShowView(SOURCE);
		const bool descriptionToSource = m_editor_view_state.Current() == SOURCE && IsSourceActive() && m_editor_view_state.Previous() == DESC;
		ShowView(DESC);
		const bool sourceToDescription = m_editor_view_state.Current() == DESC && !IsSourceActive() && m_editor_view_state.Previous() == SOURCE && isBodyHostActive();
		ShowView(SOURCE);
		ShowView(BODY);
		ShowView(DESC);
		const bool sourceBodyDescription = m_editor_view_state.Current() == DESC && m_editor_view_state.Previous() == BODY && isBodyHostActive();
		ShowView(SOURCE);
		ShowView(DESC);
		ShowView(BODY);
		const bool sourceDescriptionBody = m_editor_view_state.Current() == BODY && m_editor_view_state.Previous() == DESC && isBodyHostActive();
		bool cycles = true;
		for(int cycle = 0; cycle < 3; ++cycle)
		{
			ShowView(DESC); cycles = cycles && m_editor_view_state.Current() == DESC && isBodyHostActive();
			ShowView(SOURCE); cycles = cycles && IsSourceActive();
			ShowView(BODY); cycles = cycles && m_editor_view_state.Current() == BODY && isBodyHostActive();
		}
		const bool documentPreserved = m_doc == originalDocument && m_doc->m_body.Document() != NULL;
		OnViewTree(0, 0, NULL, treeCommandHandled);
		ShowView(DESC);
		ShowView(BODY);
		const bool hiddenTreePreferencePreserved = !_Settings.ViewDocumentTree() && !treeShown() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_RIGHT;
		OnViewTree(0, 0, NULL, treeCommandHandled);
		_Settings.SetShowTreeInDescription(true);
		CProperty savedTreeOption;
		bool treePersistence = _Settings.GetPropertyValue(L"ShowTreeInDescription", savedTreeOption);
		_Settings.SetShowTreeInDescription(false);
		treePersistence = treePersistence && _Settings.SetPropertyValue(L"ShowTreeInDescription", savedTreeOption) && _Settings.ShowTreeInDescription();
		ShowView(DESC);
		bool treeOption = treePersistence && treeShown() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
		ShowView(SOURCE);
		treeOption = treeOption && m_splitter.GetSinglePaneMode() == SPLIT_PANE_RIGHT;
		ShowView(DESC);
		treeOption = treeOption && treeShown() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
		OnViewTree(0, 0, NULL, treeCommandHandled);
		treeOption = treeOption && !_Settings.ViewDocumentTree() && m_splitter.GetSinglePaneMode() == SPLIT_PANE_RIGHT;
		OnViewTree(0, 0, NULL, treeCommandHandled);
		const EditorConfigurationSnapshot treeEnabledConfiguration = CaptureEditorConfigurationSnapshot();
		_Settings.SetShowTreeInDescription(false);
		const EditorConfigurationSnapshot treeDisabledConfiguration = CaptureEditorConfigurationSnapshot();
		treeOption = treeOption && !(treeEnabledConfiguration == treeDisabledConfiguration) &&
			!HasOnlyEditorBackgroundConfigurationChanged(treeEnabledConfiguration, treeDisabledConfiguration) &&
			!HasOnlySourceEditorConfigurationChanged(treeEnabledConfiguration, treeDisabledConfiguration);
		ApplyConfChanges(false, false);
		treeOption = treeOption && m_splitter.GetSinglePaneMode() == SPLIT_PANE_RIGHT;
		_Settings.SetShowTreeInDescription(true);
		ApplyConfChanges(false, false);
		treeOption = treeOption && m_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
		_Settings.SetShowTreeInDescription(false);
		ShowView(BODY);
		if (!originalTreePreference) OnViewTree(0, 0, NULL, treeCommandHandled);
		CStringA report;
		report.Format("hidden_container=%d\nbody_desc=%d\ndesc_body=%d\nbody_source=%d\nsource_body=%d\ndesc_source=%d\nsource_desc=%d\nsource_body_desc=%d\nsource_desc_body=%d\ncycles=%d\ndocument=%d\ntree_initial=%d\ntree_desc_hidden=%d\ntree_body_restored=%d\ntree_hidden_preference=%d\n", hiddenContainer, bodyToDescription, descriptionToBody, bodyToSource, sourceToBody, descriptionToSource, sourceToDescription, sourceBodyDescription, sourceDescriptionBody, cycles, documentPreserved, treeVisibleInitially, treeHiddenInDescription, treeRestoredInBody, hiddenTreePreferencePreserved);
		report.AppendFormat("tree_description_option=%d\n", treeOption);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(hiddenContainer && bodyToDescription && descriptionToBody && bodyToSource && sourceToBody && descriptionToSource && sourceToDescription && sourceBodyDescription && sourceDescriptionBody && cycles && documentPreserved && treeVisibleInitially && treeHiddenInDescription && treeRestoredInBody && hiddenTreePreferencePreserved && treeOption ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"archive-two-phase-runtime"))
	{
		wchar_t failedArchive[MAX_PATH] = {};
		const DWORD failedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_FAILURE_PATH", failedArchive, _countof(failedArchive));
		ShowView(SOURCE);
		const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
		char* marker = strstr(source.data(), "ARCHIVE_RUNTIME_BEFORE");
		if (marker)
		{
			const size_t offset = static_cast<size_t>(marker - source.data());
			m_source.SendMessage(SCI_SETSEL, static_cast<WPARAM>(offset), static_cast<LPARAM>(offset + strlen("ARCHIVE_RUNTIME_BEFORE")));
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("ARCHIVE_RUNTIME_UNSAVED"));
		}
		const CString filenameBefore(m_doc->m_filename);
		CString mruBefore;
		for (int index = 0; index < m_recentDocuments.List().m_arrDocs.GetSize(); ++index)
			mruBefore.AppendFormat(L"%d:%s\n", index, static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[index].szDocName));
		const FILE_OP_STATUS result = failedLength && failedLength < _countof(failedArchive) ? LoadFile(failedArchive) : FAIL;
		const bool sourceStillModified = m_source.SendMessage(SCI_GETMODIFY) != 0;
		const bool sameDocument = CString(m_doc->m_filename) == filenameBefore && !m_document_session.Location().IsArchive();
		CString mruAfter;
		for (int index = 0; index < m_recentDocuments.List().m_arrDocs.GetSize(); ++index)
			mruAfter.AppendFormat(L"%d:%s\n", index, static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[index].szDocName));
		const bool mruUnchanged = mruAfter == mruBefore;
		CStringA report;
		report.Format("open_cancelled=%d\nmodified=%d\nsame_document=%d\nmru_unchanged=%d\n", result == CANCELLED, sourceStillModified, sameDocument, mruUnchanged);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(result == CANCELLED && sourceStillModified && sameDocument && mruUnchanged ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"failed-open-runtime"))
	{
		wchar_t failedPath[MAX_PATH] = {};
		const DWORD failedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_FAILED_OPEN_PATH", failedPath, _countof(failedPath));
		FB::Doc* const original = m_doc;
		const DocumentLocation originalLocation = m_document_session.Location();
		CString mruBefore;
		for (int index = 0; index < m_recentDocuments.List().m_arrDocs.GetSize(); ++index) mruBefore.AppendFormat(L"%d:%s\n", index, static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[index].szDocName));
		// This probe verifies that a failed open preserves the current document;
		// it is not a Save-prompt scenario.  A freshly initialized MSHTML body
		// may report a transient modification, which would otherwise block the
		// unattended attempt before the missing path is evaluated.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		const FILE_OP_STATUS result = failedLength && failedLength < _countof(failedPath) ? LoadFile(failedPath) : FAIL;
		CString mruAfter;
		for (int index = 0; index < m_recentDocuments.List().m_arrDocs.GetSize(); ++index) mruAfter.AppendFormat(L"%d:%s\n", index, static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[index].szDocName));
		const bool preserved = result == FAIL && m_doc == original && FB::Doc::m_active_doc == m_doc &&
			m_document_session.Location().storagePath == originalLocation.storagePath && mruBefore == mruAfter;
		CStringA report; report.Format("failed=%d\nidentity=%d\nactive=%d\nsession=%d\nmru_unchanged=%d\n", result == FAIL, m_doc == original, FB::Doc::m_active_doc == m_doc, m_document_session.Location().storagePath == originalLocation.storagePath, mruBefore == mruAfter);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(preserved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"save-post-commit-checkpoint-runtime"))
	{
		wchar_t destination[MAX_PATH] = {};
		const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", destination, _countof(destination));
		::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", L"post-save-checkpoint-atl-oom");
		const bool saved = length && length < _countof(destination) && m_doc->Save(CString(destination));
		::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", nullptr);
		const auto checkpoint = m_doc->CaptureUndoSavepoints();
		const bool committed = saved && ::GetFileAttributesW(destination) != INVALID_FILE_ATTRIBUTES &&
			m_doc->m_namevalid && m_doc->m_filename == destination;
		const bool dirty = !checkpoint.clean && !checkpoint.hasSaved && m_doc->ConsumePostSaveChanges();
		const bool idle = !m_doc->RecoverySnapshotInProgress();
		::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", L"post-save-install-atl-oom");
		const bool installed = committed && m_doc->Save();
		::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", nullptr);
		const auto failedInstall = m_doc->CaptureUndoSavepoints();
		const bool dirtyInstall = installed && !failedInstall.clean && !failedInstall.hasSaved && m_doc->ConsumePostSaveChanges() && !m_doc->RecoverySnapshotInProgress();
		const bool retried = installed && m_doc->Save() && !m_doc->DocChanged(false) && !m_doc->ConsumePostSaveChanges();
		const bool passed = committed && dirty && idle && dirtyInstall && retried;
		CStringA report; report.Format("committed=%d\ndirty=%d\nidle=%d\ninstall_dirty=%d\nretried=%d\n", committed, dirty, idle, dirtyInstall, retried);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"save-as-failure-runtime"))
	{
		wchar_t destination[MAX_PATH] = {};
		const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", destination, _countof(destination));
		const CString filename(m_doc->m_filename), encoding(m_doc->m_encoding);
		const bool nameValid = m_doc->m_namevalid;
		const FictionBookFileType type = m_doc->GetDocumentFileType();
		const DocumentLocation location = m_document_session.Location();
		const FILE_OP_STATUS result = length && length < _countof(destination) ? SaveFile(true) : FAIL;
		const bool preserved = result == FAIL && CString(m_doc->m_filename) == filename && m_doc->m_namevalid == nameValid &&
			m_doc->GetDocumentFileType() == type && CString(m_doc->m_encoding) == encoding &&
			m_document_session.Location().storagePath == location.storagePath;
		CStringA report; report.Format("failed=%d\nfilename=%d\nnamevalid=%d\ntype=%d\nencoding=%d\nsession=%d\n", result == FAIL,
			CString(m_doc->m_filename) == filename, m_doc->m_namevalid == nameValid, m_doc->GetDocumentFileType() == type,
			CString(m_doc->m_encoding) == encoding, m_document_session.Location().storagePath == location.storagePath);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(preserved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"save-as-cancel-runtime"))
	{
		const CString filename(m_doc->m_filename), encoding(m_doc->m_encoding);
		const bool nameValid = m_doc->m_namevalid;
		const FictionBookFileType type = m_doc->GetDocumentFileType();
		const DocumentLocation location = m_document_session.Location();
		const FILE_OP_STATUS result = SaveFile(true);
		const bool preserved = result == CANCELLED && CString(m_doc->m_filename) == filename && m_doc->m_namevalid == nameValid &&
			m_doc->GetDocumentFileType() == type && CString(m_doc->m_encoding) == encoding && m_document_session.Location().storagePath == location.storagePath;
		CStringA report; report.Format("cancelled=%d\nfilename=%d\nnamevalid=%d\ntype=%d\nencoding=%d\nsession=%d\n", result == CANCELLED,
			CString(m_doc->m_filename) == filename, m_doc->m_namevalid == nameValid, m_doc->GetDocumentFileType() == type,
			CString(m_doc->m_encoding) == encoding, m_document_session.Location().storagePath == location.storagePath);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(preserved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"save-as-mru-runtime"))
	{
		const CString source(m_doc->m_filename); CString target; wchar_t path[MAX_PATH] = {};
		const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", path, _countof(path));
		if (length && length < _countof(path)) target = path;
		const int lastSeparator = target.ReverseFind(L'\\');
		const CString targetDirectory = lastSeparator >= 0 ? target.Left(lastSeparator) : CString();
		const auto directoryMatches = [&] {
			wchar_t currentDirectory[MAX_PATH] = {};
			const DWORD size = ::GetCurrentDirectoryW(_countof(currentDirectory), currentDirectory);
			return size > 0 && size < _countof(currentDirectory) && !targetDirectory.IsEmpty() && targetDirectory.CompareNoCase(currentDirectory) == 0;
		};
		const FILE_OP_STATUS first = target.IsEmpty() ? FAIL : SaveFile(true);
		const bool firstDirectory = first == OK && directoryMatches();
		const FILE_OP_STATUS repeat = first == OK ? SaveFile(true) : FAIL;
		const bool repeatDirectory = repeat == OK && directoryMatches();
		int targetCount = 0, sourceCount = 0;
		for (int i = 0; i < m_recentDocuments.List().m_arrDocs.GetSize(); ++i) { const CString item(m_recentDocuments.List().m_arrDocs[i].szDocName); if (item.CompareNoCase(target) == 0) ++targetCount; if (item.CompareNoCase(source) == 0) ++sourceCount; }
		CString beforeCancel; for (int i = 0; i < m_recentDocuments.List().m_arrDocs.GetSize(); ++i) beforeCancel.AppendFormat(L"%s\n", static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[i].szDocName));
		::SetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", NULL);
		const FILE_OP_STATUS cancelled = SaveFile(true);
		const bool cancelDirectory = cancelled == CANCELLED && directoryMatches();
		CString afterCancel; for (int i = 0; i < m_recentDocuments.List().m_arrDocs.GetSize(); ++i) afterCancel.AppendFormat(L"%s\n", static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[i].szDocName));
		wchar_t failure[MAX_PATH] = {}; const DWORD failureLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_FAIL_PATH", failure, _countof(failure));
		if (failureLength && failureLength < _countof(failure)) ::SetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", failure);
		const FILE_OP_STATUS failed = failureLength ? SaveFile(true) : FAIL;
		const bool failedDirectory = failed == FAIL && directoryMatches();
		const bool directoriesPreserved = firstDirectory && repeatDirectory && cancelDirectory && failedDirectory;
		CString afterFailure; for (int i = 0; i < m_recentDocuments.List().m_arrDocs.GetSize(); ++i) afterFailure.AppendFormat(L"%s\n", static_cast<LPCWSTR>(m_recentDocuments.List().m_arrDocs[i].szDocName));
		CString firstKey; const bool menuFirst = m_recentDocuments.List().GetFromList(ID_FILE_MRU_FIRST, firstKey) && firstKey.CompareNoCase(target) == 0;
		const bool passed = first == OK && repeat == OK && menuFirst && targetCount == 1 && sourceCount == 1 && cancelled == CANCELLED && beforeCancel == afterCancel && failed == FAIL && afterCancel == afterFailure && directoriesPreserved;
		CStringA report; report.Format("saved=%d\nfirst=%d\nunique=%d\nsource=%d\ncancel=%d\nfailed=%d\ncancel_unchanged=%d\nfailed_unchanged=%d\n", first == OK && repeat == OK, menuFirst, targetCount == 1, sourceCount == 1, cancelled == CANCELLED, failed == FAIL, beforeCancel == afterCancel, afterCancel == afterFailure);
		report.AppendFormat("directory=%d\n", directoriesPreserved);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close(); if (!passed) { ::PostQuitMessage(1); return 0; } ::PostMessage(m_hWnd, WM_CLOSE, 0, 0); return 0;
	}
	if (IsFbeTestScenario(L"save-as-mru-restart-runtime"))
	{
		wchar_t expected[MAX_PATH] = {}; const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", expected, _countof(expected));
		const CString target = length && length < _countof(expected) ? CString(expected) : CString();
		CString firstKey; const bool first = m_recentDocuments.List().GetFromList(ID_FILE_MRU_FIRST, firstKey) && firstKey.CompareNoCase(target) == 0;
		CStringA report; report.Format("order=%d\n", first); DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close(); ::PostQuitMessage(first ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"malformed-source-fallback-runtime"))
	{
		wchar_t malformedPath[MAX_PATH] = {};
		const DWORD malformedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_MALFORMED_SOURCE_PATH", malformedPath, _countof(malformedPath));
		FB::Doc* const original = m_doc;
		const DocumentLocation originalLocation = m_document_session.Location();
		// This scenario verifies malformed-source fallback, not an unrelated
		// startup document Save prompt caused by MSHTML's transient dirty bit.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		const FILE_OP_STATUS result = malformedLength && malformedLength < _countof(malformedPath) ? LoadFile(malformedPath) : FAIL;
		const bool sourceFallback = result == OK && m_doc == original && FB::Doc::m_active_doc == m_doc &&
			m_bad_xml && m_bad_filename == malformedPath && m_editor_view_state.Current() == SOURCE &&
			m_document_session.Location().storagePath == originalLocation.storagePath;
		CStringA report; report.Format("fallback=%d\nidentity=%d\nactive=%d\nsession=%d\nsource=%d\n", result == OK, m_doc == original,
			FB::Doc::m_active_doc == m_doc, m_document_session.Location().storagePath == originalLocation.storagePath, m_bad_xml && m_bad_filename == malformedPath && m_editor_view_state.Current() == SOURCE);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(sourceFallback ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"malformed-source-correction-runtime"))
	{
		wchar_t malformedPath[MAX_PATH] = {};
		const DWORD malformedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_MALFORMED_SOURCE_PATH", malformedPath, _countof(malformedPath));
		// The correction route starts by deliberately opening malformed input;
		// keep the disposable startup document from presenting a Save prompt.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		const FILE_OP_STATUS loadResult = malformedLength && malformedLength < _countof(malformedPath) ? LoadFile(malformedPath) : FAIL;
		const CStringA correctedSource("<?xml version=\"1.0\" encoding=\"utf-8\"?><FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\"><description><title-info><genre>prose</genre><author><first-name>Runtime</first-name><last-name>Correction</last-name></author><book-title>Corrected</book-title><lang>en</lang></title-info><document-info><author><nickname>FBE Next</nickname></author><program-used>FBE Next</program-used><date value=\"2026-09-14\">14 September 2026</date><id>malformed-correction-test</id><version>1.0</version></document-info></description><body><section><p>CORRECTED_MALFORMED_SOURCE</p></section></body></FictionBook>");
		if (loadResult == OK && m_bad_xml)
		{
			m_source.SendMessage(SCI_CLEARALL);
			m_source.SendMessage(SCI_APPENDTEXT, correctedSource.GetLength(), reinterpret_cast<LPARAM>(correctedSource.GetString()));
			ShowView(BODY);
		}
		MSXML2::IXMLDOMDocument2Ptr correctedDom(m_doc->CreateDOM(m_doc->m_encoding));
		const CString correctedXml(correctedDom ? static_cast<LPCWSTR>(correctedDom->xml) : L"");
		const bool corrected = loadResult == OK && m_editor_view_state.Current() == BODY && !m_bad_xml &&
			m_doc->m_filename == malformedPath && m_doc->m_namevalid &&
			m_document_session.Location().storagePath == malformedPath && correctedXml.Find(L"CORRECTED_MALFORMED_SOURCE") >= 0;
		CStringA report; report.Format("loaded=%d\nbody=%d\nbad_xml_cleared=%d\nfilename=%d\nnamevalid=%d\nsession=%d\ndom=%d\n", loadResult == OK,
			m_editor_view_state.Current() == BODY, !m_bad_xml, m_doc->m_filename == malformedPath, m_doc->m_namevalid,
			m_document_session.Location().storagePath == malformedPath, correctedXml.Find(L"CORRECTED_MALFORMED_SOURCE") >= 0);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(corrected ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"successful-open-runtime"))
	{
		wchar_t openedPath[MAX_PATH] = {};
		const DWORD openedLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SUCCESSFUL_OPEN_PATH", openedPath, _countof(openedPath));
		FB::Doc* const original = m_doc;
		// This scenario validates a successful open, not the Save prompt for
		// the disposable startup document created by the test harness.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		const FILE_OP_STATUS result = openedLength && openedLength < _countof(openedPath) ? LoadFile(openedPath) : FAIL;
		const bool opened = result == OK && m_doc != original && FB::Doc::m_active_doc == m_doc &&
			m_document_session.Location().storagePath == openedPath && m_doc->m_filename == openedPath && m_doc->m_body.Document() != NULL;
		CStringA report; report.Format("opened=%d\nidentity_changed=%d\nactive=%d\nsession=%d\nfilename=%d\nvalid=%d\n", result == OK,
			m_doc != original, FB::Doc::m_active_doc == m_doc, m_document_session.Location().storagePath == openedPath,
			m_doc->m_filename == openedPath, m_doc->m_body.Document() != NULL);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(opened ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"startup-blank-clean-runtime"))
	{
		const bool clean = m_document_session.HasDocument() && m_document_session.Location().storagePath.IsEmpty() && !DocChanged();
		const auto saved = m_doc->CaptureUndoSavepoints();
		MSHTML::IHTMLDocument3Ptr document(m_doc->m_editor.Document());
		MSHTML::IHTMLElementPtr body = document ? document->getElementById(L"fbw_body") : NULL;
		const bool bodyMatches = body && saved.hasSaved && _bstr_t(body->innerHTML) == saved.savedHtml;
		ShowView(SOURCE);
		m_source.SendMessage(SCI_GOTOPOS, 0);
		m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(" "));
		const bool editDirty = DocChanged() && m_source.SendMessage(SCI_CANUNDO);
		m_source.SendMessage(SCI_UNDO);
		const bool undoClean = !DocChanged();
		m_source.SendMessage(SCI_REDO);
		const bool redoDirty = DocChanged();
		CStringA report; report.Format("startup_clean=%d\nbody_matches=%d\nedit_dirty=%d\nundo_clean=%d\nredo_dirty=%d\n", clean, bodyMatches, editDirty, undoClean, redoDirty);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(clean && editDirty && undoClean && redoDirty ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"new-document-runtime"))
	{
		FB::Doc* const original = m_doc;
		// New-document lifecycle is tested independently from the startup
		// document's unsaved-changes prompt.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		BOOL handled = FALSE;
		OnFileNew(0, ID_FILE_NEW, NULL, handled);
		const bool created = m_doc != original && FB::Doc::m_active_doc == m_doc &&
			m_document_session.Location().storagePath.IsEmpty() && !m_document_session.Location().IsArchive() && m_doc->m_body.Document() != NULL;
		CStringA report; report.Format("created=%d\nidentity_changed=%d\nactive=%d\nsession_new=%d\nvalid=%d\n", created,
			m_doc != original, FB::Doc::m_active_doc == m_doc, m_document_session.Location().storagePath.IsEmpty() && !m_document_session.Location().IsArchive(), m_doc->m_body.Document() != NULL);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(created ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"reload-success-runtime") || IsFbeTestScenario(L"reload-failure-runtime"))
	{
		const bool expectSuccess = IsFbeTestScenario(L"reload-success-runtime");
		FB::Doc* const original = m_doc;
		const DocumentLocation originalLocation = m_document_session.Location();
		if (!expectSuccess) ::SetEnvironmentVariable(L"FBE_NEXT_FAULT_INJECT", L"api-load-return-false");
		const bool result = ReloadFile();
		if (!expectSuccess) ::SetEnvironmentVariable(L"FBE_NEXT_FAULT_INJECT", NULL);
		const bool reloadMatches = expectSuccess
			? result && m_doc != original && FB::Doc::m_active_doc == m_doc && m_doc->m_body.Document() != NULL &&
				m_document_session.Location().storagePath == originalLocation.storagePath
			: !result && m_doc == original && FB::Doc::m_active_doc == m_doc &&
				m_document_session.Location().storagePath == originalLocation.storagePath;
		CStringA report; report.Format("reloaded=%d\nidentity=%d\nactive=%d\nsession=%d\nvalid=%d\n", result,
			expectSuccess ? m_doc != original : m_doc == original, FB::Doc::m_active_doc == m_doc,
			m_document_session.Location().storagePath == originalLocation.storagePath, m_doc->m_body.Document() != NULL);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(reloadMatches ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"archive-mru-runtime"))
	{
		wchar_t secondEntry[MAX_PATH] = {}, occurrenceText[16] = {}, normalEntries[8192] = {};
		const DWORD secondLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_MRU_SECOND_ENTRY", secondEntry, _countof(secondEntry));
		::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_MRU_SECOND_OCCURRENCE", occurrenceText, _countof(occurrenceText));
		const DWORD normalLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_MRU_NORMAL_ENTRIES", normalEntries, _countof(normalEntries));
		DocumentLocation first = m_document_session.Location(), second = first;
		unsigned int occurrence = 0;
		const bool secondValid = secondLength > 0 && secondLength < _countof(secondEntry) && FbeRecentDocuments::ParseArchiveMruUnsigned(occurrenceText, occurrence);
		second.entryPath = secondEntry; second.entryOccurrence = occurrence; second.documentType = DetectFictionBookFileType(second.entryPath);
		// This scenario exercises MRU routing, not the unsaved-changes prompt.
		// A freshly loaded MSHTML document can carry a transient form-change bit.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		ResolvedOpenDocument secondResolved; FbeArchive::Error secondError;
		const bool secondFound = secondValid && FbeArchiveUi::ResolveOpenRequest(second.storagePath, secondResolved, &second, &secondError);
		const FILE_OP_STATUS secondOpen = secondFound ? LoadFile(second.storagePath, &second) : CANCELLED;
		if (secondOpen == OK) FbeRecentDocuments::RememberArchiveMruRecord(m_recentDocuments.List(), m_document_session.Location());
		if (secondOpen == OK) { m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT); }
		std::vector<FbeRecentDocuments::ArchiveMruRecord> records; FbeRecentDocuments::ReadArchiveMruRecords(records);
		const CString firstKey = FbeRecentDocuments::ArchiveMruKey(first); WORD firstCommand = 0;
		for (int offset = 0; offset < m_recentDocuments.List().m_arrDocs.GetSize() && offset <= ID_FILE_MRU_LAST - ID_FILE_MRU_FIRST; ++offset) { CString key; const WORD candidate = MruCommandId(offset); if (m_recentDocuments.List().GetFromList(candidate, key) && key == firstKey) { firstCommand = candidate; break; } }
		DocumentLocation menuFirst;
		const bool menuLookup = firstCommand != 0 && FbeRecentDocuments::FindArchiveMruRecord(firstKey, menuFirst) && FbeRecentDocuments::SameArchiveMruIdentity(menuFirst, first);
		BOOL handled = FALSE;
		const LRESULT handlerResult = secondOpen == OK && menuLookup ? OnFileOpenMRU(0, firstCommand, NULL, handled) : 1;
		const FILE_OP_STATUS firstOpen = handlerResult == 0 && FbeRecentDocuments::SameArchiveMruIdentity(m_document_session.Location(), first) ? OK : FAIL;
		const bool reopenedFirst = firstOpen == OK && FbeRecentDocuments::SameArchiveMruIdentity(m_document_session.Location(), first);
		bool normalEntriesOpened = normalLength == 0;
		if (normalLength > 0 && normalLength < _countof(normalEntries))
		{
			int position = 0;
			while (position >= 0)
			{
				const CString normal = CString(normalEntries).Tokenize(L"|", position);
				if (normal.IsEmpty()) continue;
				m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
				if (LoadFile(normal) != OK) { normalEntriesOpened = false; break; }
				FbeRecentDocuments::RememberNormalMruRecord(m_recentDocuments.List(), normal);
				normalEntriesOpened = true;
			}
		}
		FbeRecentDocuments::ReadArchiveMruRecords(records);
		bool hasFirst = false, hasSecond = false;
		for (size_t index = 0; index < records.size(); ++index) { hasFirst = hasFirst || FbeRecentDocuments::SameArchiveMruIdentity(records[index].location, first); hasSecond = hasSecond || FbeRecentDocuments::SameArchiveMruIdentity(records[index].location, second); }
		DocumentLocation missing = first; missing.entryPath = L"missing.fb2"; missing.entryOccurrence = 0;
		ResolvedOpenDocument ignored; FbeArchive::Error missingError;
		const bool missingRejected = !FbeArchiveUi::ResolveOpenRequest(first.storagePath, ignored, &missing, &missingError) && missingError.code == FbeArchive::ErrorCode::EntryNotFound;
		int menuCount = 0, visibleArchiveCount = 0; bool menuClean = true;
		const HMENU mruMenu = m_recentDocuments.List().GetMenuHandle();
		if (mruMenu != NULL) for (int index = 0; index < ::GetMenuItemCount(mruMenu); ++index)
		{
			MENUITEMINFO item = { sizeof(item) }; item.fMask = MIIM_ID;
			if (!::GetMenuItemInfo(mruMenu, index, TRUE, &item) || item.wID < ID_FILE_MRU_FIRST || item.wID > ID_FILE_MRU_LAST) continue;
			++menuCount; wchar_t caption[512] = {};
			::GetMenuString(mruMenu, item.wID, caption, _countof(caption), MF_BYCOMMAND);
			DocumentLocation captionLocation;
			if (FbeRecentDocuments::ParseArchiveMruKey(caption, captionLocation) || CString(caption).Left(2) == L"&1" || CString(caption).Left(2) == L"&2") menuClean = false;
			CString key; DocumentLocation keyLocation;
			if (m_recentDocuments.List().GetFromList(item.wID, key) && FbeRecentDocuments::ParseArchiveMruKey(key, keyLocation)) ++visibleArchiveCount;
		}
		const CString firstCaption = FbeRecentDocuments::ArchiveMruCaption(firstKey), secondCaption = FbeRecentDocuments::ArchiveMruCaption(FbeRecentDocuments::ArchiveMruKey(second));
		const bool captionsDifferent = firstCaption.Compare(secondCaption) != 0;
		const bool captionsDistinct = visibleArchiveCount < 2 || captionsDifferent;
		FbeRecentDocuments::WritePortableMru(m_recentDocuments.List());
		CStringA report; report.Format("first=%d\nsecond=%d\nmenu_lookup=%d\nsecond_found=%d\nsecond_error=%d\nsecond_open=%d\nfirst_open=%d\nreopened_first=%d\nmissing_entry=%d\narchive_records=%u\nnormal_entries=%d\nmenu_count=%d\nmenu_clean=%d\ncaption_diff=%d\ncaptions_distinct=%d\n", hasFirst, hasSecond, menuLookup, secondFound, static_cast<int>(secondError.code), secondOpen, firstOpen, reopenedFirst, missingRejected, static_cast<unsigned int>(records.size()), normalEntriesOpened, menuCount, menuClean, captionsDifferent, captionsDistinct);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(hasFirst && hasSecond && menuLookup && reopenedFirst && missingRejected && normalEntriesOpened && menuCount > 0 && menuCount <= 10 && menuClean && captionsDistinct ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"archive-mru-restart-runtime"))
	{
		std::vector<CString> order; FbeRecentDocuments::ReadMruOrder(order);
		const int count = m_recentDocuments.List().m_arrDocs.GetSize(); bool exactOrder = count == 10 && order.size() == 10, cleanMenu = true; int menuCount = 0;
		for (int index = 0; index < count && exactOrder; ++index) exactOrder = CString(m_recentDocuments.List().m_arrDocs[index].szDocName) == order[order.size() - 1 - index];
		for (int index = 0; index < count; ++index) { DocumentLocation location; if (FbeRecentDocuments::ParseArchiveMruKey(CString(m_recentDocuments.List().m_arrDocs[index].szDocName), location) && !FbeRecentDocuments::FindArchiveMruRecord(CString(m_recentDocuments.List().m_arrDocs[index].szDocName), location)) cleanMenu = false; }
		std::vector<CString> captions; const HMENU menu = m_recentDocuments.List().GetMenuHandle(); int emptyCaption = 0, rawCaption = 0, numberedCaption = 0, duplicateCaption = 0, disabledCaption = 0; bool minimalFolderContexts = false;
		if (menu == NULL) cleanMenu = false; else for (int index = 0; index < ::GetMenuItemCount(menu); ++index)
		{
			MENUITEMINFO item = { sizeof(item) }; item.fMask = MIIM_ID;
			if (!::GetMenuItemInfo(menu, index, TRUE, &item) || item.wID < ID_FILE_MRU_FIRST || item.wID > ID_FILE_MRU_LAST) continue;
			++menuCount; wchar_t text[512] = {}; ::GetMenuString(menu, index, text, _countof(text), MF_BYPOSITION); CString caption(text), parsedKey;
			item.fMask = MIIM_STATE; ::GetMenuItemInfo(menu, index, TRUE, &item); DocumentLocation parsed; if (caption == m_recentDocuments.List().m_szNoEntries) { ++emptyCaption; } if ((item.fState & (MFS_DISABLED | MFS_GRAYED)) != 0) { cleanMenu = false; ++disabledCaption; } if (FbeRecentDocuments::ParseArchiveMruKey(caption, parsed)) { cleanMenu = false; ++rawCaption; } if (caption.GetLength() > 1 && caption[0] == L'&' && caption[1] >= L'0' && caption[1] <= L'9') { cleanMenu = false; ++numberedCaption; }
			for (size_t previous = 0; previous < captions.size(); ++previous) if (captions[previous].CompareNoCase(caption) == 0) { cleanMenu = false; ++duplicateCaption; }
			captions.push_back(caption);
		}
		for (size_t i = 0; i < captions.size(); ++i) for (size_t j = i + 1; j < captions.size(); ++j)
			if ((captions[i].Find(L"A\\Books\\archive.zip") >= 0 && captions[j].Find(L"B\\Books\\archive.zip") >= 0) || (captions[i].Find(L"B\\Books\\archive.zip") >= 0 && captions[j].Find(L"A\\Books\\archive.zip") >= 0)) minimalFolderContexts = true;
		wchar_t path[MAX_PATH] = {}, entry[MAX_PATH] = {}, occurrenceText[16] = {}; ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_MRU_REOPEN_PATH", path, _countof(path)); ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_ENTRY", entry, _countof(entry)); ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_OCCURRENCE", occurrenceText, _countof(occurrenceText));
		unsigned int occurrence = 0; DocumentLocation target; target.containerKind = DetectDocumentContainerKind(path); target.storagePath = path; target.entryPath = entry; target.entryOccurrence = FbeRecentDocuments::ParseArchiveMruUnsigned(occurrenceText, occurrence) ? occurrence : 0; target.documentType = DetectFictionBookFileType(target.entryPath);
		WORD command = 0; const CString key = FbeRecentDocuments::ArchiveMruKey(target); for (int offset = 0; offset < count && offset <= ID_FILE_MRU_LAST - ID_FILE_MRU_FIRST; ++offset) { CString value; const WORD candidate = MruCommandId(offset); if (m_recentDocuments.List().GetFromList(candidate, value) && value == key) { command = candidate; break; } }
		// The restart probe exercises persisted MRU routing.  Its disposable
		// startup document can still have MSHTML's transient dirty bit set, which
		// must not surface an unattended Save prompt before the real MRU command.
		m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
		BOOL handled = FALSE; const bool reopened = command != 0 && OnFileOpenMRU(0, command, NULL, handled) == 0 && FbeRecentDocuments::SameArchiveMruIdentity(m_document_session.Location(), target);
		auto getMruItem = [&](UINT id, CString& caption, UINT& state) -> bool
		{
			const int position = FindMenuPositionByCommand(menu, id);
			if (position < 0) return false;
			wchar_t text[512] = {}; if (::GetMenuString(menu, position, text, _countof(text), MF_BYPOSITION) <= 0) return false;
			MENUITEMINFO item = { sizeof(item) }; item.fMask = MIIM_STATE;
			if (!::GetMenuItemInfo(menu, position, TRUE, &item)) return false;
			caption = text; state = item.fState; return true;
		};
		CString firstBefore, firstRussian; UINT firstBeforeState = 0, firstRussianState = 0;
		CString firstKeyBefore; const bool firstMappedBefore = m_recentDocuments.List().GetFromList(ID_FILE_MRU_FIRST, firstKeyBefore);
		const bool firstVisibleBefore = getMruItem(ID_FILE_MRU_FIRST, firstBefore, firstBeforeState);
		_Settings.SetInterfaceLanguage(FBE_INTERFACE_LANGUAGE_RUSSIAN);
		FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName()); FbeResetRuntimeLocalization(); RefreshLocalizedMainFrameUi();
		const bool russianLocaleSelected = _Settings.GetInterfaceLocaleName() == L"ru-RU";
		const CString russianLocalizedEmpty = FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.recent.empty", L"No Recent Files");
		CString firstKeyRussian; const bool firstMappedRussian = m_recentDocuments.List().GetFromList(ID_FILE_MRU_FIRST, firstKeyRussian);
		const bool firstVisibleRussian = getMruItem(ID_FILE_MRU_FIRST, firstRussian, firstRussianState);
		const bool nonEmptyMruLocalized = firstMappedBefore && firstMappedRussian && firstKeyBefore == firstKeyRussian && firstVisibleBefore && firstVisibleRussian && firstBefore == firstRussian && firstRussian != m_recentDocuments.List().m_szNoEntries && (firstRussianState & (MFS_DISABLED | MFS_GRAYED)) == 0;
		m_recentDocuments.List().m_arrDocs.RemoveAll();
		RefreshMruEmptyStateText(m_recentDocuments.List()); FbeRecentDocuments::RebuildMruMenu(m_recentDocuments.List());
		CString russianEmpty; UINT russianEmptyState = 0; int russianEmptyCount = 0;
		for (int index = 0; index < ::GetMenuItemCount(menu); ++index) { MENUITEMINFO item = { sizeof(item) }; item.fMask = MIIM_ID; if (::GetMenuItemInfo(menu, index, TRUE, &item) && item.wID >= ID_FILE_MRU_FIRST && item.wID <= ID_FILE_MRU_LAST) ++russianEmptyCount; }
		const bool russianEmptyOk = russianEmptyCount == 1 && !russianLocalizedEmpty.IsEmpty() && getMruItem(ID_FILE_MRU_FIRST, russianEmpty, russianEmptyState) && russianEmpty == russianLocalizedEmpty && (russianEmptyState & (MFS_DISABLED | MFS_GRAYED)) != 0;
		_Settings.SetInterfaceLanguage(FBE_INTERFACE_LANGUAGE_ENGLISH);
		FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName()); FbeResetRuntimeLocalization(); RefreshLocalizedMainFrameUi();
		CString englishEmpty; UINT englishEmptyState = 0; int englishEmptyCount = 0;
		for (int index = 0; index < ::GetMenuItemCount(menu); ++index) { MENUITEMINFO item = { sizeof(item) }; item.fMask = MIIM_ID; if (::GetMenuItemInfo(menu, index, TRUE, &item) && item.wID >= ID_FILE_MRU_FIRST && item.wID <= ID_FILE_MRU_LAST) ++englishEmptyCount; }
		const bool englishEmptyOk = englishEmptyCount == 1 && getMruItem(ID_FILE_MRU_FIRST, englishEmpty, englishEmptyState) && englishEmpty == L"No Recent Files" && (englishEmptyState & (MFS_DISABLED | MFS_GRAYED)) != 0;
		CStringA report; report.Format("count=%d\nmenu_count=%d\norder=%d\nclean=%d\nempty=%d\ndisabled=%d\nraw=%d\nnumbered=%d\nduplicates=%d\nfolders=%d\nreopened=%d\nlocalized_nonempty=%d\nrussian_empty=%d\nrussian_locale=%d\nenglish_empty=%d\n", count, menuCount, exactOrder, cleanMenu, emptyCaption, disabledCaption, rawCaption, numberedCaption, duplicateCaption, minimalFolderContexts, reopened, nonEmptyMruLocalized, russianEmptyOk, russianLocaleSelected, englishEmptyOk); DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(count == 10 && menuCount == 10 && exactOrder && cleanMenu && reopened && nonEmptyMruLocalized && russianEmptyOk && englishEmptyOk ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"recovery-cleanup-create"))
	{
		const auto require = [&](bool ok, const char* stage) {
			CStringA line; line.Format("%s=%d\n", stage, ok); DWORD bytes = 0;
			output.Write(line, line.GetLength(), &bytes);
			if (!ok) { output.Close(); StartupTrace::Flush(); ::TerminateProcess(::GetCurrentProcess(), 1); }
		};
		wchar_t statisticsMode[16] = {}, evidenceDirectory[MAX_PATH] = {};
		const DWORD statisticsModeLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_STATS_MODE", statisticsMode, _countof(statisticsMode));
		const bool statisticsProbe = statisticsModeLength != 0;
		const bool injectedStatistics = wcscmp(statisticsMode, L"Injected") == 0;
		if (statisticsProbe) {
			const DWORD pathLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_STATS_EVIDENCE", evidenceDirectory, _countof(evidenceDirectory));
			require(statisticsModeLength < _countof(statisticsMode) && (injectedStatistics || wcscmp(statisticsMode, L"Natural") == 0) &&
				pathLength > 0 && pathLength < _countof(evidenceDirectory), "statistics-configuration");
		}
		const auto replaceMarker = [&](const char* from, const char* to) {
			ShowView(SOURCE);
			if (!IsSourceActive()) return false;
			const auto length = m_source.SendMessage(SCI_GETLENGTH);
			if (length <= 0) return false;
			Sci_TextToFindFull marker{{0, length}, from, {}};
			if (m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&marker)) < 0) return false;
			Sci_TextToFindFull duplicate{{marker.chrgText.cpMax, length}, from, {}};
			if (m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&duplicate)) >= 0) return false;
			m_source.SendMessage(SCI_SETSEL, marker.chrgText.cpMin, marker.chrgText.cpMax);
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(to));
			ShowView(BODY);
			return m_editor_view_state.Current() == BODY && DocChanged();
		};
		// The large-book corpus assigns the exact recovery marker to perf-last.
		// After Statistics, edit the live Body text range through the normal DOM
		// edit/Undo path. A stale hidden Source buffer is never a substitute.
		const auto statisticsParagraph = [&]() -> MSHTML::IHTMLElementPtr {
			if (!m_doc || m_editor_view_state.Current() != BODY) return nullptr;
			const MSHTML::IHTMLDocument2Ptr dom(m_doc->m_body.Document());
			if (!dom) return nullptr;
			return MSHTML::IHTMLDocument3Ptr(dom)->getElementById(L"perf-last");
		};
		const auto statisticsMarkerIs = [&](const wchar_t* expected) {
			const auto paragraph = statisticsParagraph();
			return paragraph && U::scmp(paragraph->tagName, L"P") == 0 &&
				CString(static_cast<LPCWSTR>(paragraph->innerText)) == expected;
		};
		const auto replaceStatisticsBodyMarker = [&]() {
			require(statisticsMarkerIs(L"RECOVERY_CLEANUP_A"), "b-body-marker-before");
			const auto paragraph = statisticsParagraph();
			require(paragraph != nullptr, "b-body-paragraph");
			const MSHTML::IHTMLDocument2Ptr dom(m_doc->m_body.Document());
			const MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(dom->body)->createTextRange());
			require(range != nullptr, "b-body-range-created");
			require(SUCCEEDED(range->moveToElementText(paragraph)), "b-body-range-positioned");
			// The entire target paragraph is exactly one marker. Use its already
			// exact text range, otherwise narrow it via the standard text search.
			// Never search or replace outside the known paragraph.
			if (CString(static_cast<LPCWSTR>(range->text)) != L"RECOVERY_CLEANUP_A") {
				const MSHTML::IHTMLTxtRangePtr paragraphRange(range->duplicate());
				require(paragraphRange && range->findText(L"RECOVERY_CLEANUP_A", 0, 0) == VARIANT_TRUE &&
					range->compareEndPoints(L"StartToStart", paragraphRange) >= 0 &&
					range->compareEndPoints(L"EndToEnd", paragraphRange) <= 0, "b-body-range-found");
			} else require(true, "b-body-range-direct");
			require(CString(static_cast<LPCWSTR>(range->text)) == L"RECOVERY_CLEANUP_A", "b-body-range-exact");
			m_doc->m_body.SetFocus();
			require(SUCCEEDED(range->select()), "b-body-select-returned");
			const MSHTML::IHTMLTxtRangePtr selected(dom->selection->createRange());
			require(selected && CString(static_cast<LPCWSTR>(selected->text)) == L"RECOVERY_CLEANUP_A" &&
				selected->compareEndPoints(L"StartToStart", range) == 0 &&
				selected->compareEndPoints(L"EndToEnd", range) == 0, "b-body-selection-exact");
			{
				FbeDom::MarkupUndoUnitScope undo(m_doc->m_body.MarkupServices(), L"Recovery Body edit");
				range->text = L"RECOVERY_CLEANUP_B";
				undo.Close();
			}
			require(true, "b-body-native-edit-returned");
		};
		const auto replaceStatisticsSourceMarker = [&]() {
			require(IsSourceActive(), "b-source-active");
			const auto length = m_source.SendMessage(SCI_GETLENGTH);
			require(length > 0, "b-source-length");
			Sci_TextToFindFull marker{{0, length}, "RECOVERY_CLEANUP_A", {}};
			const bool found = m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&marker)) >= 0;
			Sci_TextToFindFull duplicate{{marker.chrgText.cpMax, length}, "RECOVERY_CLEANUP_A", {}};
			Sci_TextToFindFull prematureB{{0, length}, "RECOVERY_CLEANUP_B", {}};
			require(found && m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&duplicate)) < 0 &&
				m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&prematureB)) < 0, "b-source-marker-before");
			m_source.SendMessage(SCI_SETSEL, marker.chrgText.cpMin, marker.chrgText.cpMax);
			require(m_source.SendMessage(SCI_GETSELECTIONSTART) == marker.chrgText.cpMin &&
				m_source.SendMessage(SCI_GETSELECTIONEND) == marker.chrgText.cpMax, "b-source-selection-exact");
			m_source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("RECOVERY_CLEANUP_B"));
			require(m_source.SendMessage(SCI_GETSTATUS) == SC_STATUS_OK, "b-source-native-edit-returned");
			const auto updatedLength = m_source.SendMessage(SCI_GETLENGTH);
			Sci_TextToFindFull newMarker{{0, updatedLength}, "RECOVERY_CLEANUP_B", {}};
			const bool foundB = m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&newMarker)) >= 0;
			Sci_TextToFindFull duplicateB{{newMarker.chrgText.cpMax, updatedLength}, "RECOVERY_CLEANUP_B", {}};
			Sci_TextToFindFull retainedA{{0, updatedLength}, "RECOVERY_CLEANUP_A", {}};
			require(updatedLength == length && foundB &&
				newMarker.chrgText.cpMin == marker.chrgText.cpMin && newMarker.chrgText.cpMax == marker.chrgText.cpMax &&
				m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&duplicateB)) < 0 &&
				m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&retainedA)) < 0, "b-source-marker-after");
			ShowView(BODY);
			require(m_editor_view_state.Current() == BODY, "b-source-committed-body");
		};
		const CString original = m_document_session.Location().storagePath;
		const GUID identity = m_doc->ClipboardIdentity();
		const FbeRecovery::RecoveryStore store;
		CString digestOriginal, digestA, digestAfterSave, digestRetained, digestB, digestFinal;
		const CString snapshot = m_recovery.SnapshotPath();
		FbeRecovery::RestoreCandidate a = {}, b = {};
		require(m_doc->m_namevalid && !original.IsEmpty() && !store.HasSnapshot() && store.HashSnapshot(original, digestOriginal), "fresh-profile");
		require(replaceMarker("RECOVERY_CLEANUP_BASE", "RECOVERY_CLEANUP_A") &&
			(!statisticsProbe || statisticsMarkerIs(L"RECOVERY_CLEANUP_A")), "edit-a");
		require(SaveRecoveryNow() && m_recovery.GetRestoreCandidate(false, a) && a.ownership.valid &&
			a.ownership.snapshot.present && !a.ownership.sidecar.present && !a.archiveBacked &&
			store.ConfirmOwnership(a.ownership) && store.HashSnapshot(snapshot, digestA), "owned-a");
		wchar_t lockKind[20] = {}, writeMode[20] = {};
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_LOCK", lockKind, _countof(lockKind));
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_WRITE", writeMode, _countof(writeMode));
		const bool transaction = wcscmp(lockKind, L"Transaction") == 0;
		const bool timer = wcscmp(writeMode, L"Timer") == 0;
		bool statisticsSourceTransition = false;
		if (statisticsProbe) {
			require(timer || wcscmp(writeMode, L"Forced") == 0, "statistics-write-mode");
			const CString evidence(evidenceDirectory);
			require(::CopyFileW(snapshot, evidence + L"\\snapshot-a.fb2", TRUE) != FALSE, "snapshot-a-copied");
			const CString script = injectedStatistics ? evidence + L"\\statistics-failure.js" :
				U::GetProgDirFile(L"Scripts\\10_Статистика\\07_Общая статистика.js");
			require(::GetFileAttributesW(script) != INVALID_FILE_ATTRIBUTES, "statistics-script-present");
			FbeScripts::BatchScriptInvocation invocation;
			invocation.noninteractive = true;
			MSHTML::IHTMLWindow2Ptr statisticsWindow(m_doc->m_body.Document()->parentWindow);
			require(statisticsWindow && SUCCEEDED(statisticsWindow->execScript(
				L"var rc89Stats='', rc89Msg=MsgBox, rc89Ask=AskYesNo;"
				L"MsgBox=function(text){rc89Stats+=String(text)+'\\n';};"
				L"AskYesNo=function(text){MsgBox(text);return false;};"
				L"function Rc89ReadStats(){ MsgBox=rc89Msg; AskYesNo=rc89Ask; return rc89Stats; }", L"JScript")),
				"statistics-dialogs-captured");
			HRESULT statisticsResult = E_UNEXPECTED;
			{
				FbeScriptDiagnostics::ScopedDialogSuppression suppressDialogs;
				statisticsResult = m_doc->RunScript(script, true, &invocation);
			}
			const bool errorReported = FbeScriptDiagnostics::ErrorReported();
			CComVariant statisticsText;
			require(SUCCEEDED(m_doc->InvokeFunc(L"Rc89ReadStats", nullptr, 0, statisticsText)) && statisticsText.vt == VT_BSTR,
				"statistics-dialogs-restored");
			statisticsWindow = nullptr;
			CStringA result; result.Format("statistics_hresult=0x%08lX\nstatistics_error_reported=%d\n", static_cast<unsigned long>(statisticsResult),
				errorReported ? 1 : 0);
			DWORD resultBytes = 0;
			output.Write(result, result.GetLength(), &resultBytes);
			require(resultBytes == static_cast<DWORD>(result.GetLength()), "statistics-result-recorded");
			const CStringA error(CW2A(invocation.errorMessage, CP_UTF8));
			CAtlFile message;
			require(SUCCEEDED(message.Create(evidence + L"\\statistics-message.txt", GENERIC_WRITE, FILE_SHARE_READ, CREATE_NEW)), "statistics-message-created");
			DWORD messageBytes = 0;
			require(SUCCEEDED(message.Write(error.GetString(), static_cast<DWORD>(error.GetLength()), &messageBytes)) &&
				messageBytes == static_cast<DWORD>(error.GetLength()), "statistics-message-written");
			message.Close();
			const CStringA statisticsOutput(CW2A(statisticsText.bstrVal, CP_UTF8));
			require(SUCCEEDED(message.Create(evidence + L"\\statistics-output.txt", GENERIC_WRITE, FILE_SHARE_READ, CREATE_NEW)), "statistics-output-created");
			messageBytes = 0;
			require(SUCCEEDED(message.Write(statisticsOutput.GetString(), static_cast<DWORD>(statisticsOutput.GetLength()), &messageBytes)) &&
				messageBytes == static_cast<DWORD>(statisticsOutput.GetLength()), "statistics-output-written");
			message.Close();
			if (injectedStatistics) require(statisticsResult == E_FAIL && invocation.errorMessage.Find(L"RC89 statistics fault") >= 0, "statistics-controlled-failure");
			require(store.ConfirmOwnership(a.ownership) && store.HashSnapshot(snapshot, digestRetained) && digestRetained == digestA,
				"snapshot-a-retained-after-statistics");
			// Reproduce the original post-Statistics BODY -> SOURCE transition
			// separately. Its failure must not substitute a hidden Source edit
			// for the real Body edit B or bypass the independent recovery checks.
			require(statisticsMarkerIs(L"RECOVERY_CLEANUP_A") && m_doc->ClipboardIdentity() == identity,
				"statistics-source-body-before");
			ShowView(SOURCE);
			statisticsSourceTransition = IsSourceActive();
			CStringA transitionLine;
			transitionLine.Format("statistics-source-transition=%d\n", statisticsSourceTransition ? 1 : 0);
			DWORD transitionBytes = 0;
			require(SUCCEEDED(output.Write(transitionLine.GetString(), static_cast<DWORD>(transitionLine.GetLength()), &transitionBytes)) &&
				transitionBytes == static_cast<DWORD>(transitionLine.GetLength()), "statistics-source-transition-recorded");
			if (statisticsSourceTransition) ShowView(BODY);
			require(statisticsMarkerIs(L"RECOVERY_CLEANUP_A") && m_doc->ClipboardIdentity() == identity,
				"statistics-source-body-ready");
			require(store.ConfirmOwnership(a.ownership) && store.HashSnapshot(snapshot, digestRetained) && digestRetained == digestA,
				"snapshot-a-retained-after-source-transition");
			digestAfterSave = digestOriginal;
		} else {
			require((transaction || wcscmp(lockKind, L"Snapshot") == 0) && (timer || wcscmp(writeMode, L"Forced") == 0), "configuration");
			CHandle blocked(transaction ? ::CreateFileW(snapshot + L".transaction.lock", GENERIC_WRITE | DELETE, 0, nullptr,
				OPEN_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr) :
				::CreateFileW(snapshot, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
			require(blocked.m_h != INVALID_HANDLE_VALUE, "lock-acquired");
			require(SaveFile(false) == OK && !DocChanged() && m_doc->ClipboardIdentity() == identity &&
				store.HashSnapshot(original, digestAfterSave) && digestAfterSave != digestOriginal, "save-a-committed");
			require(store.HashSnapshot(snapshot, digestRetained) && digestRetained == digestA, "locked-a-retained");
			blocked.Close();
			require(store.ConfirmOwnership(a.ownership), "a-stamp-retained");
		}
		if (statisticsProbe) {
			require(statisticsMarkerIs(L"RECOVERY_CLEANUP_A"), "b-marker-before");
			if (statisticsSourceTransition) {
				// Prefer the already demonstrated user Source path for the control.
				// A second refusal is separately observable; it may only fall back
				// before any Source edit and after proving the live Body A again.
				ShowView(SOURCE);
				const bool entered = IsSourceActive();
				CStringA entryLine;
				entryLine.Format("b-source-entry=%d\n", entered ? 1 : 0);
				DWORD entryBytes = 0;
				require(SUCCEEDED(output.Write(entryLine.GetString(), static_cast<DWORD>(entryLine.GetLength()), &entryBytes)) &&
					entryBytes == static_cast<DWORD>(entryLine.GetLength()), "b-source-entry-recorded");
			}
			require(m_doc && m_doc->ClipboardIdentity() == identity, "b-document-identity-before");
		}
		const auto beforeB = m_recovery_generation;
		const auto writesBeforeStatisticsB = g_recoveryDiagnostics.written;
		if (statisticsProbe) {
			const long previousVersion = m_doc->m_body.GetVersionNumber();
			require(previousVersion >= 0, "b-markup-version-before");
			try {
				if (IsSourceActive()) {
					require(true, "b-edit-path-source");
					replaceStatisticsSourceMarker();
				} else {
					require(true, "b-edit-path-body");
					replaceStatisticsBodyMarker();
				}
			} catch (const _com_error& error) {
				StartupTrace::HResult(L"test", L"RC891", error.Error(), L"B edit COM failure");
				require(false, "b-native-edit-exception");
			} catch (const CAtlException& error) {
				StartupTrace::HResult(L"test", L"RC892", error.m_hr, L"B edit ATL failure");
				require(false, "b-native-edit-exception");
			}
			require(statisticsMarkerIs(L"RECOVERY_CLEANUP_B"), "b-live-marker-after");
			const long currentVersion = m_doc->m_body.GetVersionNumber();
			require(currentVersion >= 0 && currentVersion != previousVersion, "b-markup-version-changed");
			require(DocChanged(), "b-document-dirty");
			require(m_doc && m_doc->ClipboardIdentity() == identity, "b-document-identity-after");
			// Run the ordinary message loop so MSHTML can deliver its deferred
			// change notification for the already verified live DOM edit.
			const auto editNotificationDeadline = ::GetTickCount64() + 2000;
			while (m_recovery_generation == beforeB && ::GetTickCount64() < editNotificationDeadline) {
				MSG message{};
				if (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
					if (message.message == WM_QUIT) require(false, "message-loop-live");
					::TranslateMessage(&message);
					::DispatchMessageW(&message);
					if (!m_doc || m_doc->ClipboardIdentity() != identity || m_editor_view_state.Current() != BODY)
						require(false, "b-notification-document-stable");
				} else ::MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
			}
			require(m_recovery_generation != beforeB, "edit-b-new-generation");
		} else {
			require(replaceMarker("RECOVERY_CLEANUP_A", "RECOVERY_CLEANUP_B") && m_doc->ClipboardIdentity() == identity &&
				m_recovery_generation != beforeB, "edit-b-new-generation");
		}
		const auto generationB = m_recovery_generation;
		const auto writesBefore = statisticsProbe ? writesBeforeStatisticsB : g_recoveryDiagnostics.written;
		bool written = false;
		if (timer) {
			// Use the original application interval, debounce and worker polling, and dispatch only real messages.
			const auto deadline = ::GetTickCount64() + RECOVERY_INTERVAL_MS + RECOVERY_MAX_TYPING_DEFERRAL_MS + 30000;
			while (::GetTickCount64() < deadline && g_recoveryDiagnostics.written == writesBefore) {
				MSG message = {};
				while (::GetTickCount64() < deadline && ::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
					if (message.message == WM_QUIT) require(false, "message-loop-live");
					::TranslateMessage(&message); ::DispatchMessageW(&message);
				}
				::MsgWaitForMultipleObjectsEx(0, nullptr, 50, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
			}
			written = g_recoveryDiagnostics.written == writesBefore + 1;
		} else written = SaveRecoveryNow() && g_recoveryDiagnostics.written == writesBefore + 1;
		require(written && m_recovery_saved_generation == generationB && m_recovery_generation == generationB, "b-written-current-generation");
		require(m_recovery.GetRestoreCandidate(false, b) && b.ownership.valid && b.ownership.snapshot.present &&
			!b.ownership.sidecar.present && !b.archiveBacked && store.ConfirmOwnership(b.ownership) &&
			!store.ConfirmOwnership(a.ownership) && store.HashSnapshot(snapshot, digestB) && digestB != digestA, "b-replaced-a-stamp");
		if (statisticsProbe) require(::CopyFileW(snapshot, CString(evidenceDirectory) + L"\\snapshot-b.fb2", TRUE) != FALSE, "snapshot-b-copied");
		require(store.HashSnapshot(original, digestFinal) && digestFinal == digestAfterSave, statisticsProbe ? "original-unchanged" : "original-still-a");
		require(DocChanged() && m_doc->ClipboardIdentity() == identity, "b-remains-dirty");
		output.Close(); StartupTrace::Flush();
		::TerminateProcess(::GetCurrentProcess(), 0); // Deliberately skip graceful shutdown.
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-cleanup-verify"))
	{
		wchar_t restoredPath[MAX_PATH] = {};
		const DWORD restoredLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_RESTORED_COPY", restoredPath, _countof(restoredPath));
		bool latest = false;
		if (restoredLength) {
			ShowView(BODY);
			if (m_editor_view_state.Current() == BODY) {
				const MSHTML::IHTMLDocument2Ptr dom(m_doc->m_body.Document());
				const MSHTML::IHTMLElementPtr paragraph(MSHTML::IHTMLDocument3Ptr(dom)->getElementById(L"perf-last"));
				latest = paragraph && U::scmp(paragraph->tagName, L"P") == 0 &&
					CString(static_cast<LPCWSTR>(paragraph->innerText)) == L"RECOVERY_CLEANUP_B";
			}
		} else {
			ShowView(SOURCE);
			const auto length = IsSourceActive() ? m_source.SendMessage(SCI_GETLENGTH) : 0;
			auto containsMarker = [&](const char* marker) {
				Sci_TextToFindFull needle{{0, length}, marker, {}};
				return length > 0 && m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&needle)) >= 0;
			};
			latest = containsMarker("RECOVERY_CLEANUP_B") && !containsMarker("RECOVERY_CLEANUP_A");
		}
		const bool identity = CString(m_doc->m_filename) == L"Untitled.fb2" && !m_doc->m_namevalid && m_document_session.Location().storagePath.IsEmpty();
		const bool saveAs = DocumentSavePlan::Create(false, m_doc->m_namevalid, m_document_session.Location()).target == DocumentSaveTarget::SaveAs;
		FbeRecovery::RestoreCandidate candidate = {};
		const bool retained = m_recovery.GetRestoreCandidate(false, candidate) && candidate.ownership.valid &&
			FbeRecovery::RecoveryStore().ConfirmOwnership(candidate.ownership);
		const bool dirty = DocChanged();
		bool copied = true;
		if (restoredLength) {
			ShowView(BODY);
			copied = restoredLength < _countof(restoredPath) && !IsSourceActive() && latest && identity && saveAs && dirty && retained && m_doc->SaveRecoveryCopy(restoredPath);
		}
		CStringA report; report.Format("latest=%d identity=%d save_as=%d dirty=%d retained=%d\n", latest, identity, saveAs, dirty, retained);
		if (restoredLength) report.AppendFormat("restored_copy=%d\n", copied);
		DWORD bytes = 0; output.Write(report, report.GetLength(), &bytes); output.Close();
		::PostQuitMessage(latest && identity && saveAs && dirty && retained && copied ? 0 : 1);
		return 0;
	}


	if (IsFbeTestScenario(L"recovery-mismatch-create"))
	{
		DWORD written = 0;
		try {
			wchar_t second[MAX_PATH] = {};
			if (!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_SECOND", second, _countof(second))) CheckError(E_INVALIDARG);
			const CString firstPath = m_document_session.Location().storagePath;
			FbeRecovery::SnapshotRequest request; request.documentChanged = true; request.location = m_document_session.Location();
			const bool firstSaved = m_recovery.Save(*m_doc, request);
			wchar_t lockOldValue[4] = {}; const bool lockOld = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_LOCK_OLD", lockOldValue, _countof(lockOldValue)) == 1 && lockOldValue[0] == L'1';
			wchar_t lockSnapshotValue[4] = {}; const bool lockSnapshot = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_LOCK_SNAPSHOT", lockSnapshotValue, _countof(lockSnapshotValue)) == 1 && lockSnapshotValue[0] == L'1';
			const CString oldSidecar = m_recovery.SnapshotPath().Left(m_recovery.SnapshotPath().ReverseFind(L'\\') + 1) + L"Recovery.archive.txt";
			if (!::CopyFileW(m_recovery.SnapshotPath(), CString(second) + L".previous-snapshot", FALSE) ||
				!::CopyFileW(oldSidecar, CString(second) + L".previous-sidecar", FALSE)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
			m_doc->MarkSavePoint();
			if (IsSourceActive()) m_source.SendMessage(SCI_SETSAVEPOINT);
			const bool loaded = LoadFile(second) == OK;
			CString sidecar = m_recovery.SnapshotPath(); sidecar = sidecar.Left(sidecar.ReverseFind(L'\\') + 1) + L"Recovery.archive.txt";
			wchar_t inject[40] = {}; const bool injected = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_INJECT", inject, _countof(inject)) > 0;
			HANDLE blocked = injected ? INVALID_HANDLE_VALUE : lockSnapshot ? ::CreateFileW(m_recovery.SnapshotPath(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL) : lockOld ? ::CreateFileW(sidecar, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL) :
				::CreateFileW(sidecar + L".tmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
			if (!injected && blocked == INVALID_HANDLE_VALUE) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
			if (injected) ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", inject);
			request.location = m_document_session.Location();
			const bool secondSaved = loaded && m_recovery.Save(*m_doc, request);
			if (blocked != INVALID_HANDLE_VALUE) ::CloseHandle(blocked);
			wchar_t remainingFault[40] = {}; const bool consumed = !injected || !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", remainingFault, _countof(remainingFault));
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr);
			FbeRecovery::RestoreCandidate candidate = {};
			const bool present = m_recovery.GetRestoreCandidate(false, candidate);
			const bool stale = present && candidate.archiveBacked && candidate.archiveLocation.storagePath.CompareNoCase(firstPath) == 0;
			CStringA report; report.Format("first=%d loaded=%d second=%d candidate=%d stale=%d consumed=%d\n", firstSaved, loaded, secondSaved, present, stale, consumed);
			output.Write(report, report.GetLength(), &written); output.Close();
			::TerminateProcess(::GetCurrentProcess(), firstSaved && loaded && !secondSaved && present && consumed && stale ? 0 : 1);
		} catch (const _com_error& e) { CStringA report; report.Format("error=0x%08lX\n", static_cast<unsigned long>(e.Error())); output.Write(report, report.GetLength(), &written); output.Close(); ::TerminateProcess(::GetCurrentProcess(), 2); }
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-mismatch-verify") || IsFbeTestScenario(L"recovery-mismatch-verify-old") || IsFbeTestScenario(L"recovery-mismatch-verify-old-standalone"))
	{
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH); std::vector<char> source(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		const bool contentB = strstr(source.data(), "RECOVERY_BOOK_B") != nullptr;
		const bool contentA = strstr(source.data(), "RECOVERY_BOOK_A") != nullptr;
		const bool archive = m_document_session.Location().IsArchive();
		const bool standalone = !archive && !m_doc->m_namevalid;
		const bool saveAsRequired = DocumentSavePlan::Create(false, m_doc->m_namevalid, m_document_session.Location()).target == DocumentSaveTarget::SaveAs;
		CStringA report; report.Format("contentB=%d archive=%d save_as_required=%d\n", contentB, archive, saveAsRequired); DWORD written = 0;
		output.Write(report, report.GetLength(), &written); output.Close(); ::PostQuitMessage(IsFbeTestScenario(L"recovery-mismatch-verify-old") ? (contentA && archive ? 0 : 1) : IsFbeTestScenario(L"recovery-mismatch-verify-old-standalone") ? (contentA && standalone && saveAsRequired ? 0 : 1) : (contentB && standalone && saveAsRequired ? 0 : 1)); return 0;
	}
	if (IsFbeTestScenario(L"archive-recovery-create"))
	{
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH); std::vector<char> source(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		char* marker = strstr(source.data(), "ARCHIVE_RUNTIME_BEFORE");
		if (marker) { const size_t offset = static_cast<size_t>(marker - source.data()); m_source.SendMessage(SCI_SETSEL, offset, offset + strlen("ARCHIVE_RUNTIME_BEFORE")); m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("ARCHIVE_RUNTIME_RECOVERY")); }
		else
		{
			char* titleEnd = strstr(source.data(), "</book-title>");
			const size_t offset = titleEnd ? static_cast<size_t>(titleEnd - source.data()) : static_cast<size_t>(length);
			m_source.SendMessage(SCI_SETSEL, offset, offset);
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(" ARCHIVE_RUNTIME_RECOVERY"));
		}
		wchar_t backgroundMode[4] = {};
		const bool background = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARCHIVE_BACKGROUND",
			backgroundMode, _countof(backgroundMode)) == 1 && backgroundMode[0] == L'1';
		bool saved;
		if (background) {
			ShowView(BODY);
			const auto writesBefore = g_recoveryDiagnostics.written;
			m_recovery_last_edit_tick = 0;
			const auto finishBy = ::GetTickCount64() + 10000;
			bool pending = !IsSourceActive() && m_document_session.Location().IsArchive() && TryAutoRecovery() &&
				g_recoveryDiagnostics.written == writesBefore;
			while (pending && g_recoveryDiagnostics.written == writesBefore && ::GetTickCount64() < finishBy) {
				MSG message = {};
				::PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
				::Sleep(10);
				pending = TryAutoRecovery();
			}
			saved = pending && g_recoveryDiagnostics.written == writesBefore + 1;
		} else {
			saved = SourceToHTML() && SaveRecoveryNow();
		}
		CStringA report;
		report.Format("recovery_created=%d\n", saved);
		DWORD written = 0;
		output.Write(report, report.GetLength(), &written);
		output.Close();
		::PostQuitMessage(saved ? 0 : 1);
		return 0;
	}
	const bool testTypingRecovery = IsFbeTestScenario(L"normal-recovery-create-typing");
	if (IsFbeTestScenario(L"normal-recovery-create") || testTypingRecovery)
	{
		wchar_t importPath[MAX_PATH] = {};
		const DWORD importLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_IMPORT", importPath, _countof(importPath));
		wchar_t package[MAX_PATH] = {};
		const DWORD packageLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_PACKAGE", package, _countof(package));
		wchar_t sourceSeed[MAX_PATH] = {};
		const DWORD seedLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_NEW_SOURCE", sourceSeed, _countof(sourceSeed));
		bool prepared = true;
		if (packageLength && packageLength < _countof(package)) {
			const bool isEpub = CString(package).Right(5).CompareNoCase(L".epub") == 0;
			const wchar_t* pluginId = isEpub ? L"import-epub" : L"import-fb3";
			const wchar_t* inputVariable = isEpub ? L"FBE_NEXT_TEST_IMPORT_EPUB_PATH" : L"FBE_NEXT_TEST_IMPORT_FB3_PATH";
			int index = 0;
			for (; index < m_plugins.ImportPlugins().GetSize(); ++index) {
				const auto* plugin = m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[index]);
				if (plugin && plugin->id == pluginId) break;
			}
			const auto generation = m_document_session.OpenGeneration();
			if (index < m_plugins.ImportPlugins().GetSize()) {
				m_doc->MarkSavePoint();
				::SetEnvironmentVariableW(inputVariable, package);
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", pluginId);
				SendMessage(WM_COMMAND, ID_IMPORT_BASE + index);
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", testTypingRecovery ? L"normal-recovery-create-typing" : L"normal-recovery-create");
				::SetEnvironmentVariableW(inputVariable, nullptr);
			}
			prepared = m_document_session.OpenGeneration() != generation && !m_doc->m_namevalid &&
				m_document_session.Location().storagePath.IsEmpty();
		} else if (importLength) {
			const auto imported = FB::Doc::CreateDetachedScriptingXml();
			DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
			prepared = importLength < _countof(importPath) && imported->load(_variant_t(importPath)) == VARIANT_TRUE &&
				lifecycle.Import(imported, L"Imported.fb2").Succeeded();
			if (prepared) {
				PresentImportedDocument();
				prepared = !m_doc->m_namevalid && m_document_session.Location().storagePath.IsEmpty();
			}
		}
		ShowView(SOURCE);
		if (seedLength) {
			std::wstring seed;
			prepared = !m_doc->m_namevalid && !packageLength && !importLength && seedLength < _countof(sourceSeed) &&
				FbeRuntimeLocalization::ReadUtf8TextFile(sourceSeed, seed);
			if (prepared) {
				const CStringA utf8(CW2A(seed.c_str(), CP_UTF8));
				m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(utf8.GetString()));
			}
		}
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		char* marker = strstr(source.data(), "Runtime");
		if (prepared && (importLength || packageLength)) {
			marker = strstr(source.data(), "</book-title>");
			if (marker) {
				const auto offset = static_cast<sptr_t>(marker - source.data());
				m_source.SendMessage(SCI_SETSEL, offset, offset);
				m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(" RECOVERY_NORMAL"));
			}
		}
		else if (marker) { const size_t offset = static_cast<size_t>(marker - source.data()); m_source.SendMessage(SCI_SETSEL, offset, offset + strlen("Runtime")); m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("RECOVERY_NORMAL")); }
		bool saved = prepared && marker != nullptr;
		if (saved && testTypingRecovery) {
			ShowView(BODY);
			saved = !IsSourceActive();
		} else if (saved) {
			saved = SourceToHTML();
		}
		if (saved && testTypingRecovery)
		{
			const ULONGLONG writesBefore = g_recoveryDiagnostics.written;
			m_recovery_typing_deadline = 0;
			MarkRecoveryDirty();
			const bool deferred = TryAutoRecovery() && m_recovery_typing_deadline > ::GetTickCount64() &&
				g_recoveryDiagnostics.written == writesBefore;
			const ULONGLONG deadline = m_recovery_typing_deadline;
			MarkRecoveryDirty();
			const bool keptDeadline = deferred && TryAutoRecovery() && m_recovery_typing_deadline == deadline &&
				g_recoveryDiagnostics.written == writesBefore;
			// Expire the pending deadline with the last edit still inside debounce.
			MarkRecoveryDirty();
			m_recovery_typing_deadline = ::GetTickCount64();
			const auto capturedGeneration = m_recovery_generation;
			const bool started = keptDeadline && TryAutoRecovery() && m_recovery_typing_deadline == 0 &&
				g_recoveryDiagnostics.written == writesBefore &&
				::GetFileAttributesW(m_recovery.SnapshotPath()) == INVALID_FILE_ATTRIBUTES;
            // Advance both UI-only preparation stages before modelling a
            // newer edit while the immutable background worker is running.
            const bool backgroundPrepared = started && TryAutoRecovery() && TryAutoRecovery();
			MarkRecoveryDirty();
			const ULONGLONG finishBy = ::GetTickCount64() + 10000;
			bool polling = backgroundPrepared;
			while (polling && g_recoveryDiagnostics.written == writesBefore && ::GetTickCount64() < finishBy) {
				MSG message = {};
				::PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
				::Sleep(10);
				polling = TryAutoRecovery();
			}
			saved = polling && g_recoveryDiagnostics.written == writesBefore + 1 &&
				m_recovery_saved_generation == capturedGeneration &&
				m_recovery_saved_generation != m_recovery_generation;
		}
		else if (saved)
			saved = SaveRecoveryNow();
		CStringA report;
		report.Format("recovery_created=%d\n", saved);
		DWORD written = 0;
		output.Write(report, report.GetLength(), &written);
		output.Close();
		wchar_t waitForCrash[2] = {};
		if (saved && ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_WAIT_FOR_CRASH", waitForCrash, _countof(waitForCrash)) == 1 &&
			waitForCrash[0] == L'1') ::Sleep(INFINITE);
		::PostQuitMessage(saved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"source-link-normalization-parity"))
	{
		DWORD written = 0;
		bool applied = false, undo = false, redo = false, fault = false;
		wchar_t mode[12] = {};
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_LINK_CASE", mode, _countof(mode));
		const bool linkFaultCase = wcscmp(mode, L"link-fault") == 0;
		const bool faultCase = linkFaultCase || wcscmp(mode, L"fault") == 0;
		const bool legacyCase = wcscmp(mode, L"legacy") == 0;
		const bool commentRoundtrip = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_COMMENT_ROUNDTRIP", nullptr, 0) != 0;
		const bool importFailureProbe = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_IMPORT_FAILURE", nullptr, 0) != 0;
		bool reopened = !commentRoundtrip;
		bool importFailureSafe = !importFailureProbe;
		bool completed = false;
		try {
			ShowView(SOURCE);
			if (!IsSourceActive()) CheckError(E_FAIL);
			auto readSource = [&]() {
				const auto length = m_source.SendMessage(SCI_GETLENGTH);
				std::vector<char> bytes(static_cast<size_t>(length) + 1);
				m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(bytes.data()));
				return std::string(bytes.data(), static_cast<size_t>(length));
			};
			auto replaceSource = [&](const char* oldText, const char* newText) {
				const auto source = readSource();
				const size_t index = source.find(oldText);
				if (index == std::string::npos) CheckError(E_FAIL);
				m_source.SendMessage(SCI_SETSEL, index, index + strlen(oldText));
				m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(newText));
			};
			replaceSource("SOURCE_LINK_BEFORE", "SOURCE_LINK_AFTER");
			replaceSource("#note\"", "file:///D:/FBE/main.html#note\"");
			const std::string edited = readSource();
			if (importFailureProbe) {
				const MSHTML::IHTMLDocument2Ptr current(m_doc->m_body.Document());
				CheckError(current->parentWindow->execScript(L"var fbeTestFailBeforeBodyAttach = true;", L"JScript"));
				try { ShowView(BODY); } catch (const _com_error&) {}
				importFailureSafe = IsSourceActive() && readSource() == edited;
				if (!importFailureSafe) CheckError(E_FAIL);
				CheckError(current->parentWindow->execScript(L"if(fbeTestFailBeforeBodyAttach) throw new Error('injected import failure was not reached');", L"JScript"));
			}
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_LINK_NORMALIZATION", legacyCase ? L"legacy" : nullptr);
			if (faultCase) ::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", linkFaultCase ? L"source-link-only-after" : L"normalize-live");
			StartupTrace::Event(L"normalization", L"N157", L"operation=source import parity probe started");
			bool rejected = false;
			try { ShowView(BODY); }
			catch (const _com_error&) { if (!faultCase) throw; rejected = true; }
			StartupTrace::Event(L"normalization", L"N158", L"operation=source import parity probe ended");
			const MSHTML::IHTMLDocument3Ptr html(m_doc->m_body.Document());
			auto links = [&]() {
				const MSHTML::IHTMLElement2Ptr paragraph(html->getElementById(L"link-probe"));
				if (!paragraph) CheckError(E_FAIL);
				const MSHTML::IHTMLElementCollectionPtr anchors(paragraph->getElementsByTagName(L"A"));
				if (!anchors || anchors->length != 2) CheckError(E_FAIL);
				const MSHTML::IHTMLElementPtr internal(anchors->item(_variant_t(0L), _variant_t()));
				const MSHTML::IHTMLElementPtr external(anchors->item(_variant_t(1L), _variant_t()));
				if (!internal || !external) CheckError(E_FAIL);
				return std::make_pair(_bstr_t(internal->getAttribute(L"href", 2)), _bstr_t(external->getAttribute(L"href", 2)));
			};
			const _bstr_t original(L"file:///D:/FBE/main.html#note"), fixed(L"#note"), remote(L"https://example.test/a#external");
			const auto after = links();
			if (faultCase) {
				fault = (rejected || IsSourceActive()) && IsSourceActive() && readSource() == edited &&
					!::GetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", nullptr, 0) && after.first == original && after.second == remote;
			} else {
				const MSHTML::IHTMLElementPtr root(html->getElementById(L"fbw_body")), paragraph(html->getElementById(L"link-probe"));
				if (!root || !paragraph) CheckError(E_FAIL);
				const _bstr_t normalizedMarkup(root->innerHTML);
				applied = !IsSourceActive() && after.first == fixed && after.second == remote &&
					CString(static_cast<const wchar_t*>(_bstr_t(paragraph->innerText))).Find(L"SOURCE_LINK_AFTER") >= 0;
				m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
				const auto undone = links();
				undo = undone.first == original && undone.second == remote;
				SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
				const auto redone = links();
				redo = redone.first == fixed && redone.second == remote && normalizedMarkup == _bstr_t(root->innerHTML);
				auto writeMarkup = [&](const wchar_t* suffix, const _bstr_t& markup) {
					CAtlFile file;
					const CString path = CString(AU::_ARGS.source_memory_benchmark_path) + suffix;
					CheckError(file.Create(path, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS));
					const CStringA bytes(CW2A(static_cast<const wchar_t*>(markup), CP_UTF8));
					CheckError(file.Write(bytes, static_cast<DWORD>(bytes.GetLength())));
				};
				writeMarkup(L".html", normalizedMarkup);
				const auto xml = m_doc->CreateDOM(m_doc->m_encoding, true, false);
				if (!xml) CheckError(E_FAIL);
				writeMarkup(L".xml", _bstr_t(xml->xml));
				if (commentRoundtrip) {
					const CString filename(m_doc->m_filename);
					if (filename.IsEmpty() || !m_doc->Save() || LoadFile(filename) != OK)
						CheckError(E_FAIL);
					const auto loadedXml = m_doc->CreateDOM(m_doc->m_encoding, true, false);
					if (!loadedXml) CheckError(E_FAIL);
					writeMarkup(L".reopened.xml", _bstr_t(loadedXml->xml));
					reopened = true;
				}
			}
			completed = true;
		} catch (...) {}
		::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_LINK_NORMALIZATION", nullptr);
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", nullptr);
		const bool passed = completed && (faultCase ? fault : applied && undo && redo && reopened && importFailureSafe);
		CStringA report;
		report.Format("applied=%d\nundo=%d\nredo=%d\nfault=%d\nreopened=%d\nimport_failure_safe=%d\n", applied, undo, redo, fault, reopened, importFailureSafe);
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"source-normalization-parity"))
	{
		DWORD written = 0;
		bool parity = false, history = false, fallback = false, merge = false, fault = false;
		bool xmlEqual = false, htmlEqual = false, namespacedRoot = false, localRoot = false;
		bool selectionBefore = false, selectionOptimized = false, selectionLegacy = false;
		bool comment = false, table = false, emptyLine = false, binary = false, fallbackXmlEqual = false, fallbackStrong = false;
		long mergedCount = -1;
		bool mergedText = false;
		try {
			ShowView(BODY);
			const MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			const MSHTML::IHTMLDocument3Ptr html(document);
			const MSHTML::IHTMLElementPtr root(html->getElementById(L"fbw_body"));
			const MSHTML::IHTMLElementPtr paragraph(html->getElementById(L"probe-paragraph"));
			const MSHTML::IHTMLElementPtr note(html->getElementById(L"probe-undo"));
			if (!root || !paragraph || !note) CheckError(E_FAIL);
			CheckError(document->parentWindow->execScript(
				L"var p=document.getElementById('probe-undo'),r=document.body.createTextRange();"
				L"r.moveToElementText(p);if(!r.findText('Note before',0,0))throw new Error('history fixture');"
				L"window.external.BeginUndoUnit(document,'before Source normalization');"
				L"try{r.select();r.text='Note after';}finally{window.external.EndUndoUnit(document);}", L"JScript"));
			auto writeMarkup = [&](const CString& suffix, const _bstr_t& markup) {
				CAtlFile file;
				const CString path = CString(AU::_ARGS.source_memory_benchmark_path) + suffix;
				CheckError(file.Create(path, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS));
				const CStringA bytes(CW2A(static_cast<const wchar_t*>(markup), CP_UTF8));
				CheckError(file.Write(bytes, static_cast<DWORD>(bytes.GetLength())));
			};
			auto capture = [&](bool legacy, const wchar_t* name) {
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_NORMALIZATION", legacy ? L"legacy" : nullptr);
				const auto result = m_doc->CreateDOM(m_doc->m_encoding, true, false);
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_NORMALIZATION", nullptr);
				if (!result) CheckError(E_FAIL);
				writeMarkup(CString(name) + L".xml", _bstr_t(result->xml));
				writeMarkup(CString(name) + L".html", _bstr_t(root->innerHTML));
				return result;
			};
			// The construction DOM's legacy SetAttr creates unprefixed id
			// attributes in FBNS. Their serialized XML has ordinary unqualified
			// id attributes. Query the actual emitted XML as Source users see it.
			auto parseOutput = [](const MSXML2::IXMLDOMDocument2Ptr& source) {
				const auto result = FB::Doc::CreateDetachedScriptingXml();
				if (result->loadXML(source->xml) != VARIANT_TRUE) CheckError(E_FAIL);
				result->setProperty(L"SelectionLanguage", L"XPath");
				result->setProperty(L"SelectionNamespaces", L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'");
				return result;
			};
			const MSHTML::IHTMLBodyElementPtr htmlBody(document->body);
			auto probeRange = [&]() {
				MSHTML::IHTMLTxtRangePtr range(htmlBody->createTextRange());
				range->moveToElementText(html->getElementById(L"probe-paragraph"));
				if (range->findText(L"Before", 0, 0) != VARIANT_TRUE) CheckError(E_FAIL);
				return range;
			};
			auto selectionMatches = [&]() {
				const MSHTML::IHTMLTxtRangePtr actual(document->selection->createRange());
				const auto expected = probeRange();
				return actual && _bstr_t(actual->text) == _bstr_t(L"Before") &&
					actual->compareEndPoints(L"StartToStart", expected) == 0 &&
					actual->compareEndPoints(L"EndToEnd", expected) == 0;
			};
			m_doc->m_body.SetFocus(); probeRange()->select();
			selectionBefore = selectionMatches();
			StartupTrace::Event(L"normalization", L"N154", L"operation=source proof parity probe started");
			// Use the exact serialization entry point of SourceDocumentTransfer,
			// including the normal description, body, table and binary paths.
			const auto optimized = capture(false, L".optimized");
			selectionOptimized = selectionMatches();
			const _bstr_t optimizedXml(optimized->xml), optimizedHtml(root->innerHTML);
			const auto legacy = capture(true, L".legacy");
			selectionLegacy = selectionMatches();
			xmlEqual = optimizedXml == _bstr_t(legacy->xml);
			htmlEqual = optimizedHtml == _bstr_t(root->innerHTML);
			const auto parsedOptimized = parseOutput(optimized);
			namespacedRoot = !!parsedOptimized->selectSingleNode(L"/fb:FictionBook");
			localRoot = !!parsedOptimized->selectSingleNode(L"/*[local-name()='FictionBook']");
			comment = !!parsedOptimized->selectSingleNode(L"//comment()[contains(.,'retained')]");
			table = !!parsedOptimized->selectSingleNode(L"//fb:table/fb:tr/fb:th");
			emptyLine = !!parsedOptimized->selectSingleNode(L"//fb:empty-line");
			binary = !!parsedOptimized->selectSingleNode(L"//fb:binary[@id='image']");
			parity = xmlEqual && htmlEqual && namespacedRoot && localRoot && comment && table && emptyLine && binary &&
				selectionBefore && selectionOptimized && selectionLegacy;
			m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
			const bool undone = _bstr_t(note->innerText) == _bstr_t(L"Note before");
			SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
			history = undone && _bstr_t(note->innerText) == _bstr_t(L"Note after");
			paragraph->innerHTML = L"<B>Fallback formatting</B>";
			const auto normalized = capture(false, L".fallback");
			const auto normalizedLegacy = capture(true, L".fallback-legacy");
			fallbackXmlEqual = _bstr_t(normalized->xml) == _bstr_t(normalizedLegacy->xml);
			fallbackStrong = !!parseOutput(normalized)->selectSingleNode(L"//fb:p[@id='probe-paragraph']/fb:strong[text()='Fallback formatting']");
			fallback = fallbackXmlEqual && fallbackStrong;
			paragraph->innerHTML = L"<STRONG>first</STRONG> <STRONG>second</STRONG>";
			const auto merged = capture(false, L".merged");
			const auto parsedMerged = parseOutput(merged);
			const auto format = parsedMerged->selectNodes(L"//fb:p[@id='probe-paragraph']/fb:strong");
			mergedCount = format ? format->length : -1;
			mergedText = mergedCount == 1 && _bstr_t(format->item[0]->text) == _bstr_t(L"first second");
			merge = mergedCount == 1 && mergedText;
			const _bstr_t beforeFault(root->innerHTML);
			::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", L"normalize-remove");
			const auto rejected = m_doc->CreateDOM(m_doc->m_encoding, true, false);
			fault = !rejected && !::GetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", nullptr, 0) &&
				beforeFault == _bstr_t(root->innerHTML);
		} catch (...) {}
		::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_NORMALIZATION", nullptr);
		::SetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", nullptr);
		const bool passed = parity && history && fallback && merge && fault;
		CStringA report;
		report.Format("parity=%d\nhistory=%d\nfallback=%d\nmerge=%d\nfault=%d\n"
			"xml_equal=%d\nhtml_equal=%d\nnamespace_root=%d\nlocal_root=%d\ncomment=%d\ntable=%d\nempty_line=%d\nbinary=%d\n"
			"selection_before=%d\nselection_optimized=%d\nselection_legacy=%d\n"
			"fallback_xml_equal=%d\nfallback_strong=%d\nmerge_count=%ld\nmerge_text=%d\n",
			parity, history, fallback, merge, fault, xmlEqual, htmlEqual, namespacedRoot, localRoot,
			comment, table, emptyLine, binary, selectionBefore, selectionOptimized, selectionLegacy,
			fallbackXmlEqual, fallbackStrong, mergedCount, mergedText);
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-normalization-parity"))
	{
		DWORD written = 0;
		bool passed = false;
		try {
			const MSHTML::IHTMLDocument3Ptr html(m_doc->m_body.Document());
			const MSHTML::IHTMLElementPtr root(html->getElementById(L"fbw_body"));
			const MSHTML::IHTMLElementPtr paragraph(html->getElementById(L"probe-paragraph"));
			if (!root || !paragraph) _com_issue_error(E_FAIL);
			auto capture = [&](const wchar_t* suffix, bool legacy) {
				const _bstr_t before(root->innerHTML);
				const CString path = CString(AU::_ARGS.source_memory_benchmark_path) + suffix;
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_NORMALIZATION", legacy ? L"legacy" : nullptr);
				const bool saved = m_doc->SaveRecoveryCopy(path);
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_NORMALIZATION", nullptr);
				const auto result = FB::Doc::CreateDetachedScriptingXml();
				if (!saved || before != _bstr_t(root->innerHTML) || result->load(_variant_t(path.GetString())) != VARIANT_TRUE)
					_com_issue_error(E_FAIL);
				return _bstr_t(result->xml);
			};
			const auto optimized = capture(L".canonical-optimized.fb2", false);
			const auto legacy = capture(L".canonical-legacy.fb2", true);
			// B must be converted to STRONG on an orphan clone. The live
			// document and its existing undo nodes must remain unchanged.
			paragraph->innerHTML = L"<B>Fallback formatting</B>";
			const auto fallback = capture(L".fallback.fb2", false);
			const auto fallbackLegacy = capture(L".fallback-legacy.fb2", true);
			passed = optimized == legacy && fallback == fallbackLegacy;
		} catch (...) {
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_NORMALIZATION", nullptr);
		}
		CStringA report;
		report.Format("parity=%d\n", passed);
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"background-recovery-generation"))
	{
        DWORD written = 0;
        bool passed = false;
        try {
            m_doc->MarkSavePoint();
            if (!m_recovery.BeginBackground(*m_doc, m_document_session.Location())) CheckError(E_FAIL);
            m_backgroundRecoveryIdentity = m_doc->ClipboardIdentity();
            m_backgroundRecoveryGeneration = m_recovery_generation;
            const MSHTML::IHTMLDocument3Ptr html(m_doc->m_body.Document());
            const MSHTML::IHTMLElementPtr paragraph(html->getElementById(L"probe-paragraph"));
            if (!paragraph) CheckError(E_FAIL);
            paragraph->innerText = L"Generation changed";
            MarkRecoveryDirty();
            m_recovery_last_edit_tick = 0;
            // A stale pre-worker capture is discarded, then the one-shot
            // retry captures the newer revision rather than starving recovery.
            const auto writes = g_recoveryDiagnostics.written;
            const auto generation = m_recovery_generation;
            bool polling = TryAutoRecovery();
            const ULONGLONG deadline = ::GetTickCount64() + 10000;
            MSG message = {};
            while (polling && g_recoveryDiagnostics.written == writes && ::GetTickCount64() < deadline) {
                ::PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
                ::Sleep(10);
                polling = TryAutoRecovery();
            }
            const auto snapshot = FB::Doc::CreateDetachedScriptingXml();
            if (!polling || g_recoveryDiagnostics.written != writes + 1 ||
                snapshot->load(_variant_t(m_recovery.SnapshotPath().GetString())) != VARIANT_TRUE) CheckError(E_FAIL);
            const MSXML2::IXMLDOMNodePtr saved(snapshot->selectSingleNode(L"//*[@id='probe-paragraph']"));
            passed = saved && _bstr_t(saved->text) == _bstr_t(L"Generation changed") &&
                m_recovery_saved_generation == generation;
        } catch (...) {}
        CStringA report;
        report.Format("generation_saved=%d\n", passed);
        output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
        output.Close();
        ::PostQuitMessage(passed ? 0 : 1);
        return 0;
	}
	if (IsFbeTestScenario(L"background-recovery-source"))
	{
		DWORD written = 0;
        bool passed = false;
        try {
            m_doc->MarkSavePoint();
            if (!m_recovery.BeginBackground(*m_doc, m_document_session.Location())) CheckError(E_FAIL);
            m_backgroundRecoveryIdentity = m_doc->ClipboardIdentity();
            m_backgroundRecoveryGeneration = m_recovery_generation;
            ShowView(SOURCE);
            if (!IsSourceActive()) CheckError(E_FAIL);
            const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
            std::vector<char> source(static_cast<size_t>(length) + 1);
            m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
            const char* title = strstr(source.data(), "<book-title>Original</book-title>");
            if (!title) CheckError(E_FAIL);
            const sptr_t offset = static_cast<sptr_t>(title - source.data() + strlen("<book-title>"));
            m_source.SendMessage(SCI_SETSEL, offset, offset + strlen("Original"));
            m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("Source changed"));
            MarkRecoveryDirty();
            m_recovery_last_edit_tick = 0;
            if (!TryAutoRecovery()) CheckError(E_FAIL);
            const auto snapshot = FB::Doc::CreateDetachedScriptingXml();
            if (snapshot->load(_variant_t(m_recovery.SnapshotPath().GetString())) != VARIANT_TRUE) CheckError(E_FAIL);
            const MSXML2::IXMLDOMNodePtr savedTitle(snapshot->selectSingleNode(L"//*[local-name()='book-title']"));
            passed = savedTitle && _bstr_t(savedTitle->text) == _bstr_t(L"Source changed") &&
                m_recovery.FinishBackground(true, m_document_session.Location()) == FbeRecovery::BackgroundResult::Idle;
        } catch (...) {}
        CStringA report;
        report.Format("source_saved=%d\n", passed);
        output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
        output.Close();
        ::PostQuitMessage(passed ? 0 : 1);
        return 0;
	}
	if (IsFbeTestScenario(L"background-recovery-close") ||
		IsFbeTestScenario(L"background-recovery-replace") || IsFbeTestScenario(L"background-recovery-save") ||
        IsFbeTestScenario(L"background-recovery-force"))
	{
		using FbeRecovery::BackgroundResult;
		const bool close = IsFbeTestScenario(L"background-recovery-close");
		const bool save = IsFbeTestScenario(L"background-recovery-save");
        const bool force = IsFbeTestScenario(L"background-recovery-force");
		const GUID originalIdentity = m_doc->ClipboardIdentity();
		const CString snapshot = m_recovery.SnapshotPath();
		const bool initiallyAbsent = ::GetFileAttributesW(snapshot) == INVALID_FILE_ATTRIBUTES;
		m_doc->MarkSavePoint();
		const bool started = initiallyAbsent && m_recovery.BeginBackground(*m_doc, m_document_session.Location());
        wchar_t phase[16] = {};
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CANCEL_PHASE", phase, _countof(phase));
        bool prepared = started;
        if (prepared && (wcscmp(phase, L"build") == 0 || wcscmp(phase, L"worker") == 0))
            prepared = m_recovery.FinishBackground(true, m_document_session.Location()) == BackgroundResult::Pending;
        if (prepared && wcscmp(phase, L"worker") == 0)
            prepared = m_recovery.FinishBackground(true, m_document_session.Location()) == BackgroundResult::Pending;
		bool changedDocument = false;
        CString forcedDigest;
		if (prepared && close) {
			BOOL handled = FALSE;
			OnFileClose(0, ID_FILE_CLOSE, nullptr, handled);
			changedDocument = !m_document_session.HasDocument();
		} else if (prepared && save) {
			changedDocument = SaveFile(false) == OK && m_document_session.HasDocument() &&
				m_doc->ClipboardIdentity() == originalIdentity && !DocChanged();
        } else if (prepared && force) {
            FbeRecovery::SnapshotRequest request;
            request.documentChanged = true;
            request.location = m_document_session.Location();
            changedDocument = m_recovery.Save(*m_doc, request) && FbeRecovery::RecoveryStore::HashSnapshot(snapshot, forcedDigest);
		} else if (prepared) {
			wchar_t replacement[MAX_PATH] = {};
			const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_REPLACEMENT", replacement, _countof(replacement));
			changedDocument = length > 0 && length < _countof(replacement) && LoadFile(replacement) == OK &&
				m_document_session.HasDocument() && m_doc->ClipboardIdentity() != originalIdentity;
		}
		BackgroundResult result = BackgroundResult::Idle;
		if (started) {
			const bool applicable = m_doc && m_document_session.HasDocument() &&
				m_doc->ClipboardIdentity() == originalIdentity;
			const ULONGLONG deadline = ::GetTickCount64() + 10000;
			do {
				result = m_recovery.FinishBackground(applicable, m_document_session.Location());
				if (result == BackgroundResult::Pending) {
					MSG message = {};
					::PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
					::Sleep(10);
				}
			} while (result == BackgroundResult::Pending && ::GetTickCount64() < deadline);
		}
		const bool discarded = result == BackgroundResult::Discarded || (force && result == BackgroundResult::Idle);
		const bool absent = ::GetFileAttributesW(snapshot) == INVALID_FILE_ATTRIBUTES;
        CString finalDigest;
        const bool preserved = force && !absent && FbeRecovery::RecoveryStore::HashSnapshot(snapshot, finalDigest) && finalDigest == forcedDigest;
		CStringA report;
		report.Format("started=%d\ndocument_changed=%d\ndiscarded=%d\nold_snapshot_absent=%d\nforced_snapshot_preserved=%d\n",
			prepared, changedDocument, discarded, absent, preserved);
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(prepared && changedDocument && discarded && (force ? preserved : absent) ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-missing-baseline"))
	{
		const bool cleanBefore = !DocChanged();
		m_recoveryBinaryValid = false; // Simulate a failed previous baseline capture.
		m_recovery_last_edit_tick = 0;
		const ULONGLONG firstBefore = g_recoveryDiagnostics.written;
		const bool firstWritten = finishAutomaticRecovery() && g_recoveryDiagnostics.written == firstBefore + 1;
		m_recovery_last_edit_tick = 0;
		const ULONGLONG secondBefore = g_recoveryDiagnostics.written;
		const bool noExtra = finishAutomaticRecovery() && g_recoveryDiagnostics.written == secondBefore;
		CStringA row;
		row.Format("clean-before=%d first-written=%d no-extra=%d\n", cleanBefore, firstWritten, noExtra);
		DWORD written = 0;
		output.Write(row, row.GetLength(), &written);
		output.Close();
		::PostQuitMessage(cleanBefore && firstWritten && noExtra ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-crash-create") || IsFbeTestScenario(L"recovery-binary-revision") || IsFbeTestScenario(L"recovery-binary-reverted"))
	{
		const bool reverted = IsFbeTestScenario(L"recovery-binary-reverted");
		wchar_t directory[32768] = {};
		::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		const CString root(directory);
		_Settings.SetScriptsFolder(root);
		DWORD written = 0;
		auto report = [&](const char* text) { output.Write(text, static_cast<DWORD>(strlen(text)), &written); output.Flush(); };
		auto probeDocument = [&](const char* label, MSHTML::IHTMLDocument2Ptr doc) {
			CComPtr<IDispatch> script; DISPID id = DISPID_UNKNOWN; LPOLESTR name = const_cast<LPOLESTR>(L"apiRunCmd");
			const HRESULT scriptHr = doc ? doc->get_Script(&script) : E_POINTER;
			const HRESULT nameHr = script ? script->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_SYSTEM_DEFAULT, &id) : E_POINTER;
			MSHTML::IHTMLDocument4Ptr doc4(doc);
			_bstr_t url(doc4 ? doc4->URLUnencoded : L""), ready(doc ? doc->readyState : L"");
			MSHTML::IHTMLDocument3Ptr doc3(doc); const bool userCmd = doc3 && doc3->getElementById(L"userCmd");
			CStringA row; row.Format("probe-%s-script=0x%08lX name=0x%08lX url=%s ready=%s userCmd=%d\n", label, static_cast<unsigned long>(scriptHr), static_cast<unsigned long>(nameHr), CStringA(CW2A(static_cast<const wchar_t*>(url), CP_UTF8)).GetString(), CStringA(CW2A(static_cast<const wchar_t*>(ready), CP_UTF8)).GetString(), userCmd); report(row);
		};
		probeDocument("body", m_doc->m_body.Document());
		probeDocument("browser", MSHTML::IHTMLDocument2Ptr(m_doc->m_editor.Browser()->Document));
		m_doc->RunScript(root + L"\\first.js");
		m_recovery_last_edit_tick = 0; // Only remove the typing delay, never the generation check.
		const ULONGLONG beforeFirst = g_recoveryDiagnostics.written;
		const bool firstWritten = finishAutomaticRecovery() && g_recoveryDiagnostics.written == beforeFirst + 1;
		CStringA first; first.Format("first-written=%d generation=%llu saved=%llu\n", firstWritten, m_recovery_generation, m_recovery_saved_generation); report(first);
		m_doc->RunScript(root + L"\\binary.js");
		CComVariant result;
		const bool binaryChanged = SUCCEEDED(m_doc->InvokeFunc(L"CompatResult", nullptr, 0, result, true)) &&
			result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
		bool binaryReverted = !reverted;
		if (reverted) {
			m_doc->RunScript(root + L"\\revert.js");
			result.Clear();
			binaryReverted = SUCCEEDED(m_doc->InvokeFunc(L"CompatResult", nullptr, 0, result, true)) &&
				result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
		}
		m_recovery_last_edit_tick = 0;
		const ULONGLONG beforeSecond = g_recoveryDiagnostics.written;
		const bool recoveryFinished = finishAutomaticRecovery();
		const ULONGLONG secondWrites = g_recoveryDiagnostics.written - beforeSecond;
		const bool secondWritten = recoveryFinished && secondWrites == 1;
		CStringA second; second.Format("binary-changed=%d second-written=%d generation=%llu saved=%llu\nbinary-reverted=%d\n", binaryChanged, secondWritten, m_recovery_generation, m_recovery_saved_generation, binaryReverted); report(second);
		m_doc->RunScript(root + L"\\noop.js");
		m_recovery_last_edit_tick = 0;
		const ULONGLONG beforeNoop = g_recoveryDiagnostics.written;
		const bool noExtraWrite = finishAutomaticRecovery() && g_recoveryDiagnostics.written == beforeNoop;
		CStringA last; last.Format("noop-no-extra-write=%d\n", noExtraWrite); report(last);
		const bool ready = firstWritten && binaryChanged && binaryReverted && (reverted ? secondWrites == 0 : secondWritten) && noExtraWrite;
		if (IsFbeTestScenario(L"recovery-binary-crash-create") && ready) {
			report("crash-ready=1\n");
			output.Close();
			::Sleep(INFINITE); // The isolated test harness terminates this process.
		}
		output.Close();
		::PostQuitMessage(ready ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"normal-recovery-verify"))
	{
		ShowView(SOURCE); const sptr_t length = m_source.SendMessage(SCI_GETLENGTH); std::vector<char> source(static_cast<size_t>(length) + 1); m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
        wchar_t contentMode[16] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_VERIFY_CONTENT", contentMode, _countof(contentMode));
        bool payload = strstr(source.data(), "RECOVERY_NORMAL") != NULL;
        if (wcscmp(contentMode, L"binary") == 0) payload = strstr(source.data(), "CQgHBg==") && strstr(source.data(), "payload.bin") && strstr(source.data(), "Recovery");
        else if (wcscmp(contentMode, L"links") == 0) payload = strstr(source.data(), "FAirst") && strstr(source.data(), "#target") && strstr(source.data(), "Recovery");
		wchar_t expectedBinary[64] = {};
		const DWORD binaryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_EXPECTED_BINARY", expectedBinary, _countof(expectedBinary));
		const bool checkBinary = binaryLength > 0 && binaryLength < _countof(expectedBinary);
		const bool binaryRestored = checkBinary && strstr(source.data(), CW2A(expectedBinary, CP_UTF8));
		const bool priorEditRestored = strstr(source.data(), "Edited") != nullptr;
		if (checkBinary) payload = binaryRestored && priorEditRestored;
        const bool identity = CString(m_doc->m_filename) == L"Untitled.fb2" && !m_doc->m_namevalid && m_document_session.Location().storagePath.IsEmpty();
		const bool dirty = DocChanged();
		const CString snapshot(m_recovery.SnapshotPath());
		const bool retained = ::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES;
		CStringA report;
		report.Format("payload=%d\nidentity=%d\ndirty=%d\nretained=%d\n", payload, identity, dirty, retained);
		if (checkBinary) report.AppendFormat("binary-restored=%d\nprior-edit-restored=%d\n", binaryRestored, priorEditRestored);
		bool passed = payload && identity && dirty && retained;
		wchar_t destination[MAX_PATH] = {};
		const DWORD pathLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_SAVE_PATH", destination, _countof(destination));
		if (pathLength && pathLength < _countof(destination)) {
			const char* marker = strstr(source.data(), "RECOVERY_NORMAL");
			if (marker) {
				const auto offset = static_cast<sptr_t>(marker - source.data());
				m_source.SendMessage(SCI_SETSEL, offset, offset + strlen("RECOVERY_NORMAL"));
				m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("RECOVERY_EDITED"));
			}
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", destination);
			const bool held = m_doc->BeginUserSave();
			const bool busy = held && SaveFile(true) == FAIL &&
				m_doc->GetLastSaveError() == HRESULT_FROM_WIN32(ERROR_BUSY) &&
				::GetFileAttributesW(destination) == INVALID_FILE_ATTRIBUTES &&
				::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES && DocChanged();
			if (held) m_doc->EndUserSave();
			const CString blockedPath = CString(destination) + L"\\missing.fb2";
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", blockedPath);
			const bool writeFailed = marker && SaveFile(true) == FAIL &&
				FAILED(m_doc->GetLastSaveError()) && ::GetFileAttributesW(blockedPath) == INVALID_FILE_ATTRIBUTES;
			const bool preserved = writeFailed && ::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES &&
				DocChanged() && !m_doc->m_namevalid && m_document_session.Location().storagePath.IsEmpty();
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", destination);
			wchar_t nativeSave[2] = {};
			const bool useNative = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_NATIVE_SAVE", nativeSave, _countof(nativeSave)) == 1 && nativeSave[0] == L'1';
			const auto saveRestored = [&]() {
				if (!useNative) return SaveFile(true) == OK;
				auto& probe = FileCloseSaveDialogProbe::Current();
				probe.active = true;
				probe.ready = false;
				probe.target = destination;
				const DWORD threadId = ::GetCurrentThreadId();
				std::atomic<bool> done{false};
				std::thread driver([&] {
					const ULONGLONG deadline = ::GetTickCount64() + 5000;
					while (!done && ::GetTickCount64() < deadline) {
						if (probe.ready) {
							HWND button = nullptr;
							::EnumThreadWindows(threadId, [](HWND window, LPARAM data) -> BOOL {
								const HWND ok = ::GetDlgItem(window, IDOK);
								if (!::IsWindowVisible(window) || !::IsWindowEnabled(ok) || !::GetDlgItem(window, IDCANCEL)) return TRUE;
								*reinterpret_cast<HWND*>(data) = ok;
								return FALSE;
							}, reinterpret_cast<LPARAM>(&button));
							if (button && ::PostMessageW(button, BM_CLICK, 0, 0)) return;
						}
						::Sleep(10);
					}
				});
				const bool success = SaveFile(true) == OK;
				done = true;
				driver.join();
				probe.active = false;
				return success && probe.ready;
			};
			const bool saved = preserved && saveRestored() && ::GetFileAttributesW(destination) != INVALID_FILE_ATTRIBUTES &&
				m_doc->m_namevalid && m_doc->m_filename == destination &&
				m_document_session.Location().storagePath == destination && !DocChanged();
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", nullptr);
			const bool cleaned = saved && ::GetFileAttributesW(snapshot) == INVALID_FILE_ATTRIBUTES;
			bool reopened = false;
			if (saved && LoadFile(destination) == OK && !IsSourceActive() && !DocChanged()) {
				const CString xml(static_cast<LPCWSTR>(m_doc->CreateDOMForAnalysis()->xml));
				reopened = xml.Find(L"RECOVERY_EDITED") >= 0;
			}
			report.AppendFormat("busy=%d\nwrite_failed=%d\npreserved=%d\nsaved=%d\ncleaned=%d\nreopened=%d\n",
				busy, writeFailed, preserved, saved, cleaned, reopened);
			passed = passed && busy && writeFailed && preserved && saved && cleaned && reopened;
		}
		DWORD written = 0;
		output.Write(report, report.GetLength(), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"archive-recovery-verify"))
	{
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH); std::vector<char> source(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		const bool archive = m_document_session.Location().IsArchive(); const bool fbd = m_doc->GetDocumentFileType() == FictionBookFileType::Fbd;
		const bool payload = strstr(source.data(), "ARCHIVE_RUNTIME_RECOVERY") != NULL;
		const CString snapshot(m_recovery.SnapshotPath());
		const bool retained = ::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES;
		const bool saved = archive && payload && retained && SaveFile(false) == OK;
		const bool cleaned = saved && ::GetFileAttributesW(snapshot) == INVALID_FILE_ATTRIBUTES;
		CStringA report; report.Format("archive=%d\nfbd=%d\nrecovery_payload=%d\nretained=%d\ncleaned=%d\n",
			archive, fbd, payload, retained, cleaned);
		DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close();
		::PostQuitMessage(cleaned ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"archive-recovery-external-verify"))
	{
		ShowView(SOURCE);
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH); std::vector<char> source(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		char* marker = strstr(source.data(), "ARCHIVE_RUNTIME_RECOVERY");
		if (marker) { const size_t offset = static_cast<size_t>(marker - source.data()); m_source.SendMessage(SCI_SETSEL, offset, offset + strlen("ARCHIVE_RUNTIME_RECOVERY")); m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("ARCHIVE_RUNTIME_EXTERNAL")); }
		::SetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_SAVE_ERROR", NULL);
		const bool blocked = marker != NULL && SourceToHTML() && SaveFile(false) == FAIL;
		wchar_t errorCode[16] = {};
		const bool modifiedExternally = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_SAVE_ERROR", errorCode, _countof(errorCode)) > 0 &&
			_wtoi(errorCode) == static_cast<int>(FbeArchive::ErrorCode::ModifiedExternally);
		CStringA report; report.Format("archive=%d\nblocked=%d\nmodified_externally=%d\nerror_code=%S\n", m_document_session.Location().IsArchive(), blocked, modifiedExternally, errorCode); DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close(); ::PostQuitMessage(blocked && modifiedExternally ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"table-roundtrip"))
	{
		const ULONGLONG start = ::GetTickCount64();
		auto appendTablePhase = [&](const char* phase)
		{
			const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
			std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
			m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
			auto countTag = [&](const char* tag) -> long { long count = 0; for (const char* position = source.data(); (position = strstr(position, tag)) != NULL; ++position) ++count; return count; };
			const FbeSourceDiagnostics::ProcessMemorySnapshot memory = FbeSourceDiagnostics::GetProcessMemorySnapshot();
			CStringA row;
			row.Format("%s\t%I64u\t%I64u\t%I64u\t%ld\t%ld\t%ld\t%ld\r\n", phase,
				::GetTickCount64() - start, static_cast<unsigned __int64>(memory.privateBytes), static_cast<unsigned __int64>(memory.workingSetBytes),
				countTag("<table"), countTag("<tr"), countTag("<td"), countTag("<th"));
			DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		CStringA header("phase\telapsed_ms\tprivate_bytes\tworking_set_bytes\ttable_count\ttr_count\ttd_count\tth_count\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written); output.Flush();
		appendTablePhase("open-complete");
		for (int cycle = 1; cycle <= 5; ++cycle)
		{
			CStringA phase; phase.Format("source-%d-start", cycle); appendTablePhase(phase);
			ShowView(SOURCE); phase.Format("source-%d-complete", cycle); appendTablePhase(phase);
			phase.Format("body-%d-start", cycle); appendTablePhase(phase);
			ShowView(BODY); phase.Format("body-%d-complete", cycle); appendTablePhase(phase);
		}
		appendTablePhase("save-1-start");
		if (!m_doc->Save())
		{
			appendTablePhase("save-1-failed;phase=save-1;operation=Save;actual_hresult=unavailable;symbolic_hresult=unavailable");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		appendTablePhase("save-1-complete");
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"save-decision-quit-new") ||
		IsFbeTestScenario(L"save-decision-quit-open") ||
		IsFbeTestScenario(L"save-decision-quit-close"))
	{
		// Exercise the real operation and DiscardChanges gate. A real modal
		// dialog receives WM_QUIT, which must remain a non-answer and retain its
		// exit code; the -b report does not bypass the close confirmation here.
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
        wchar_t binaryMode[4] = {};
        const bool binaryOnly=::GetEnvironmentVariableW(L"FBE_NEXT_TEST_DECISION_BINARY",binaryMode,_countof(binaryMode))==1 && binaryMode[0]==L'1';
        bool edited=false;
        if (binaryOnly) {
            MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document()->parentWindow);
            const wchar_t* script=L"var n=new ActiveXObject('Msxml2.DOMDocument.6.0');n.loadXML('<data/>');n.documentElement.dataType='bin.base64';n.documentElement.text='CQgHBg==';document.all.binobj.getElementsByTagName('DIV')[0].base64data=n.documentElement.nodeTypedValue;";
            edited=window && SUCCEEDED(window->execScript(_bstr_t(script),_bstr_t(L"JScript")));
        } else {
		    ShowView(SOURCE);
		    const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
		    std::vector<char> source(static_cast<size_t>(length) + 1);
		    m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(source.data()));
		    char* marker = strstr(source.data(), "SAVE_DECISION_ORIGINAL");
		    if(marker != NULL) {
			    const sptr_t start = static_cast<sptr_t>(marker - source.data());
			    m_source.SendMessage(SCI_SETSEL, start, start + strlen("SAVE_DECISION_ORIGINAL"));
			    m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("SAVE_DECISION_DIRTY"));
                edited=true;
		    }
        }
		const bool dirtyBefore = edited && DocChanged();
		const bool savedRecovery = dirtyBefore && SaveRecoveryNow();
		const CString snapshot = m_recovery.SnapshotPath();
		const bool recoveryBefore = savedRecovery && ::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES;
		FB::Doc* const original = m_doc;
		const CString filename = m_doc->m_filename;
		const DWORD mainThread = ::GetCurrentThreadId();
		bool found = false, posted = false;
		std::thread driver([&]()
		{
			HWND dialog = NULL;
			for(int retry = 0; retry < 500 && dialog == NULL; ++retry)
			{
				dialog = ::FindWindowW(L"FBEThemedMessageDialog", NULL);
				if(dialog == NULL) ::Sleep(10);
			}
			found = dialog != NULL;
			posted = ::PostThreadMessageW(mainThread, WM_QUIT, 73, 0) != FALSE;
		});
		bool cancelled = false;
		if(IsFbeTestScenario(L"save-decision-quit-new"))
		{
			BOOL handled = FALSE;
			OnFileNew(0, ID_FILE_NEW, NULL, handled);
			cancelled = m_doc == original;
		}
		else if(IsFbeTestScenario(L"save-decision-quit-open"))
		{
			wchar_t path[MAX_PATH] = {};
			const DWORD pathLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_DECISION_OPEN_PATH", path, _countof(path));
			cancelled = pathLength > 0 && pathLength < _countof(path) && LoadFile(path) == CANCELLED;
		}
		else
		{
			BOOL handled = FALSE;
			OnClose(WM_CLOSE, 0, 0, handled);
			cancelled = ::IsWindow(m_hWnd) != FALSE;
		}
		driver.join();
		const bool retained = cancelled && m_doc == original && m_doc->m_filename == filename &&
			DocChanged() && ::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES;
		CStringA report; report.Format("dirty_before\t%d\r\nrecovery_before\t%d\r\ndialog_found\t%d\r\nquit_posted\t%d\r\noperation_cancelled\t%d\r\ndocument_retained\t%d\r\nrecovery_retained\t%d\r\n",
			dirtyBefore ? 1 : 0, recoveryBefore ? 1 : 0, found ? 1 : 0, posted ? 1 : 0,
			cancelled ? 1 : 0, retained ? 1 : 0,
			::GetFileAttributesW(snapshot) != INVALID_FILE_ATTRIBUTES ? 1 : 0);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		return 0; // The modal dialog reposted WM_QUIT with code 73.
	}
	if (IsFbeTestScenario(L"settings-editor-page-runtime"))
	{
		// Standalone page fixtures have a main-frame parent, not SettingsDlg.
		// Exercise Validate/Commit explicitly; the full-dialog smoke covers OK.
		CStringA report("case\tpassed\r\n");
		auto append = [&](const char* name, bool passed)
		{
			CStringA row; row.Format("%s\t%d\r\n", name, passed ? 1 : 0);
			report += row;
		};
		const CString missingCustom(L"C:\\FBE-missing-background.gif");
		_Settings.SetEditorBackgroundKind(L"custom");
		_Settings.SetEditorBackgroundCustomPath(missingCustom);
		_Settings.SetColorBG(CLR_DEFAULT);
		_Settings.SetColorFG(CLR_DEFAULT);
		{
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			const HWND picker = ::GetDlgItem(window, IDC_EDITOR_BACKGROUND_IMAGE);
			const int count = static_cast<int>(::SendMessageW(picker, CB_GETCOUNT, 0, 0));
			const bool selected = count >= 2 && ::SendMessageW(picker, CB_GETCURSEL, 0, 0) == count - 1;
			if(page.Validate()) page.Commit();
			append("missing-custom-ok", window != NULL && selected &&
				_Settings.GetEditorBackgroundKind() == L"custom" && _Settings.GetEditorBackgroundCustomPath() == missingCustom &&
				_Settings.GetColorBG() == CLR_DEFAULT && _Settings.GetColorFG() == CLR_DEFAULT);
			page.DestroyWindow();
		}
		_Settings.SetEditorBackgroundKind(L"builtin");
		_Settings.SetEditorBackgroundId(L"removed-preset");
		{
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			if(page.Validate()) page.Commit();
			const HWND picker = ::GetDlgItem(window, IDC_EDITOR_BACKGROUND_IMAGE);
			const bool unavailableSelected = ::SendMessageW(picker, CB_GETCURSEL, 0, 0) == ::SendMessageW(picker, CB_GETCOUNT, 0, 0) - 1;
			append("missing-builtin-ok", window != NULL && unavailableSelected && _Settings.GetEditorBackgroundKind() == L"builtin" &&
				_Settings.GetEditorBackgroundId() == L"removed-preset");
			page.DestroyWindow();
		}
		{
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			const HWND picker = ::GetDlgItem(window, IDC_EDITOR_BACKGROUND_IMAGE);
			::SendMessageW(picker, CB_SETCURSEL, 0, 0);
			::SendMessageW(window, WM_COMMAND, MAKEWPARAM(IDC_EDITOR_BACKGROUND_IMAGE, CBN_SELCHANGE), reinterpret_cast<LPARAM>(picker));
			if(page.Validate()) page.Commit();
			append("missing-builtin-select-none", window != NULL && _Settings.GetEditorBackgroundKind() == L"none");
			page.DestroyWindow();
		}
		_Settings.SetEditorBackgroundKind(L"custom");
		_Settings.SetEditorBackgroundCustomPath(missingCustom);
		{
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			const HWND picker = ::GetDlgItem(window, IDC_EDITOR_BACKGROUND_IMAGE);
			::SendMessageW(picker, CB_SETCURSEL, 0, 0);
			::SendMessageW(window, WM_COMMAND, MAKEWPARAM(IDC_EDITOR_BACKGROUND_IMAGE, CBN_SELCHANGE), reinterpret_cast<LPARAM>(picker));
			page.CancelChanges();
			append("custom-cancel", window != NULL && _Settings.GetEditorBackgroundKind() == L"custom" &&
				_Settings.GetEditorBackgroundCustomPath() == missingCustom);
			page.DestroyWindow();
		}
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		_Settings.SetEditorBackgroundKind(L"none");
		_Settings.SetColorFG(RGB(230, 20, 20));
		_Settings.SetColorBG(RGB(20, 40, 220));
		{
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			const EditorBackgroundColors defaults = EditorBackgrounds::ResolveBodyColors(
				CLR_DEFAULT, CLR_DEFAULT, L"none", L"", ThemeManager::IsHighContrast());
			const EditorBackgroundColors automaticForeground = EditorBackgrounds::ResolveBodyColors(
				CLR_DEFAULT, RGB(20, 40, 220), L"none", L"", ThemeManager::IsHighContrast());
			const EditorBackgroundColors automaticBackground = EditorBackgrounds::ResolveBodyColors(
				RGB(230, 20, 20), CLR_DEFAULT, L"none", L"", ThemeManager::IsHighContrast());
			append("explicit-colors-automatic-swatches", window != NULL &&
				page.m_foreground.GetColor() == RGB(230, 20, 20) && page.m_background.GetColor() == RGB(20, 40, 220) &&
				page.m_foreground.GetDefaultColor() == automaticForeground.foreground &&
				page.m_background.GetDefaultColor() == automaticBackground.background &&
				page.m_backgroundPreview.m_foreground == RGB(230, 20, 20) &&
				page.m_backgroundPreview.m_background == RGB(20, 40, 220));
			BOOL handled = FALSE;
			page.m_foreground.SetColor(CLR_DEFAULT);
			page.OnPreviewColorChanged(0, NULL, handled);
			append("foreground-automatic-preview", window != NULL &&
				page.m_foreground.GetColor() == CLR_DEFAULT &&
				page.m_foreground.GetDefaultColor() == automaticForeground.foreground &&
				page.m_backgroundPreview.m_foreground == automaticForeground.foreground &&
				page.m_backgroundPreview.m_background == RGB(20, 40, 220));
			page.m_background.SetColor(CLR_DEFAULT);
			page.OnPreviewColorChanged(0, NULL, handled);
			append("background-automatic-preview", window != NULL &&
				page.m_background.GetColor() == CLR_DEFAULT &&
				page.m_background.GetDefaultColor() == defaults.background &&
				page.m_backgroundPreview.m_foreground == defaults.foreground &&
				page.m_backgroundPreview.m_background == defaults.background);
			if(page.Validate()) page.Commit();
			m_doc->ApplyConfChanges();
			MSHTML::IHTMLDocument3Ptr document3(m_doc->m_body.Document());
			MSHTML::IHTMLElementPtr style(document3 ? document3->getElementById(L"fbe-runtime-body-colors") : NULL);
			MSHTML::IHTMLStyleElementPtr styleElement(style);
			MSHTML::IHTMLStyleSheetPtr sheet(styleElement ? styleElement->styleSheet : NULL);
			CString css(sheet ? static_cast<LPCWSTR>(sheet->cssText) : L"");
			css.MakeLower();
			CString expectedForeground, expectedBackground;
			expectedForeground.Format(L"#%02x%02x%02x", GetRValue(defaults.foreground),
				GetGValue(defaults.foreground), GetBValue(defaults.foreground));
			expectedBackground.Format(L"#%02x%02x%02x", GetRValue(defaults.background),
				GetGValue(defaults.background), GetBValue(defaults.background));
			append("automatic-settings-body", _Settings.GetColorFG() == CLR_DEFAULT &&
				_Settings.GetColorBG() == CLR_DEFAULT && css.Find(expectedForeground) >= 0 &&
				css.Find(expectedBackground) >= 0);
			page.DestroyWindow();
		}
		{
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			BOOL handled = FALSE;
			page.m_foreground.SetColor(RGB(230, 20, 20));
			page.m_background.SetColor(RGB(20, 40, 220));
			page.OnPreviewColorChanged(0, NULL, handled);
			const bool preview = page.m_backgroundPreview.m_foreground == RGB(230, 20, 20) &&
				page.m_backgroundPreview.m_background == RGB(20, 40, 220);
			if(page.Validate()) page.Commit();
			append("automatic-to-explicit", window != NULL && preview &&
				_Settings.GetColorFG() == RGB(230, 20, 20) && _Settings.GetColorBG() == RGB(20, 40, 220));
			page.DestroyWindow();
		}
		auto verifyAutomaticPair = [&](const char* name, InterfaceTheme theme, const wchar_t* kind, const wchar_t* id,
			DWORD foreground, DWORD background, COLORREF expectedForeground, COLORREF expectedBackground)
		{
			ThemeManager::SetSelectedTheme(theme);
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
			_Settings.SetEditorBackgroundKind(kind); _Settings.SetEditorBackgroundId(id);
			_Settings.SetColorFG(foreground); _Settings.SetColorBG(background);
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			const bool lowContrast = EditorBackgrounds::HasLowTextContrast(expectedForeground, expectedBackground);
			const CString expectedTitle = FbeLoadRuntimeStringByKey(
				lowContrast ? L"fbe.settings.editor.low_contrast" : L"fbe.settings.editor.preview",
				lowContrast ? L"Preview — low text contrast" : L"Preview");
			const bool previewAndSwatches = window != NULL &&
				page.m_backgroundPreview.m_foreground == expectedForeground && page.m_backgroundPreview.m_background == expectedBackground &&
				(foreground != CLR_DEFAULT || page.m_foreground.GetDefaultColor() == expectedForeground) &&
				(background != CLR_DEFAULT || page.m_background.GetDefaultColor() == expectedBackground) &&
				U::GetWindowText(page.GetDlgItem(IDC_EDITOR_PREVIEW_GROUP)) == expectedTitle;
			if(page.Validate()) page.Commit();
			m_doc->ApplyConfChanges();
			MSHTML::IHTMLDocument3Ptr document3(m_doc->m_body.Document());
			MSHTML::IHTMLElementPtr style(document3 ? document3->getElementById(L"fbe-runtime-body-colors") : NULL);
			MSHTML::IHTMLStyleElementPtr styleElement(style);
			MSHTML::IHTMLStyleSheetPtr sheet(styleElement ? styleElement->styleSheet : NULL);
			CString css(sheet ? static_cast<LPCWSTR>(sheet->cssText) : L""); css.MakeLower();
			CString expectedForegroundCss, expectedBackgroundCss;
			expectedForegroundCss.Format(L"#%02x%02x%02x", GetRValue(expectedForeground), GetGValue(expectedForeground), GetBValue(expectedForeground));
			expectedBackgroundCss.Format(L"#%02x%02x%02x", GetRValue(expectedBackground), GetGValue(expectedBackground), GetBValue(expectedBackground));
			append(name, previewAndSwatches && css.Find(expectedForegroundCss) >= 0 && css.Find(expectedBackgroundCss) >= 0);
			page.DestroyWindow();
		};
		verifyAutomaticPair("dark-white-background-auto-text", INTERFACE_THEME_DARK, L"none", L"", CLR_DEFAULT, RGB(255, 255, 255), RGB(0, 0, 0), RGB(255, 255, 255));
		verifyAutomaticPair("dark-black-text-auto-background", INTERFACE_THEME_DARK, L"none", L"", RGB(0, 0, 0), CLR_DEFAULT, RGB(0, 0, 0), RGB(32, 32, 32));
		verifyAutomaticPair("light-black-background-auto-text", INTERFACE_THEME_LIGHT, L"none", L"", CLR_DEFAULT, RGB(0, 0, 0), RGB(255, 255, 255), RGB(0, 0, 0));
		verifyAutomaticPair("light-white-text-auto-background", INTERFACE_THEME_LIGHT, L"none", L"", RGB(255, 255, 255), CLR_DEFAULT, RGB(255, 255, 255), RGB(255, 255, 255));
		verifyAutomaticPair("explicit-body-colors", INTERFACE_THEME_DARK, L"none", L"", RGB(12, 34, 56), RGB(210, 190, 170), RGB(12, 34, 56), RGB(210, 190, 170));
		verifyAutomaticPair("builtin-background-automatic", INTERFACE_THEME_DARK, L"builtin", L"12_graphite_dark", CLR_DEFAULT, CLR_DEFAULT, RGB(232, 232, 232), RGB(61, 61, 60));
		const bool savedSoftHyphens = _Settings.ShowSoftHyphens();
		for(int dark = 0; dark < 2; ++dark)
		{
			ThemeManager::SetSelectedTheme(dark ? INTERFACE_THEME_DARK : INTERFACE_THEME_LIGHT);
			_Settings.SetEditorBackgroundKind(L"none");
			_Settings.SetColorBG(dark ? RGB(32, 32, 32) : RGB(255, 255, 255));
			_Settings.SetColorFG(dark ? RGB(255, 255, 255) : RGB(0, 0, 0));
			_Settings.SetShowSoftHyphens(false);
			CSettingsEditorPage page;
			const HWND window = page.Create(m_hWnd);
			const HWND button = window ? ::GetDlgItem(window, IDC_SHOW_SOFT_HYPHENS) : NULL;
			if(window)
			{
				page.StageBodyFontFamily(L"Arial");
				page.StageBodyFontSize(12);
			}
			const unsigned int initialLoads = page.m_cachedBackgroundLoadCount;
			RECT rc = {}; if(window) page.m_backgroundPreview.GetClientRect(&rc);
			const int width = rc.right - rc.left, height = rc.bottom - rc.top;
			const bool ready = window && button && width > 0 && height > 0;
			const CString& sampleText = page.m_backgroundPreview.m_text;
			const int cyrillic = sampleText.Find(L"Съешь ещё этих мягких французских булок, да выпей чаю.\r\n");
			const int latin = sampleText.Find(L"The quick brown fox jumps over the lazy dog.\r\n");
			const int digits = sampleText.Find(L"0123456789\r\n");
			const int lookalikes = sampleText.Find(L"O0О · AА · BВ · CС · EЕ · HН · KК · MМ · PР · TТ · XХ\r\n");
			append(dark ? "multilingual-sample-dark" : "multilingual-sample-light",
				ready && cyrillic >= 0 && cyrillic < latin && latin < digits && digits < lookalikes);
			auto click = [&](bool checked) {
				if(!ready) return false;
				::SendMessageW(button, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
				::SendMessageW(window, WM_COMMAND, MAKEWPARAM(IDC_SHOW_SOFT_HYPHENS, BN_CLICKED), reinterpret_cast<LPARAM>(button));
				return (::SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED) == checked;
			};
			RECT marker = {};
			int lineHeight = 0;
			auto capture = [&](const RECT& area, bool expectOverflow, std::vector<COLORREF>& pixels) {
				if(!ready || area.right <= 0 || area.bottom <= 0) return false;
				CImage canvas;
				if(!canvas.Create(area.right, area.bottom, 32)) return false;
				HDC dc = canvas.GetDC();
				if(!dc) return false;
				const int contentHeight = page.m_backgroundPreview.PaintPreview(dc, area, expectOverflow ? INT_MAX : 0);
				HFONT previous = page.m_backgroundPreview.m_font ? static_cast<HFONT>(::SelectObject(dc, page.m_backgroundPreview.m_font)) : NULL;
				TEXTMETRIC metrics = {}; SIZE advance = {};
				const bool measured = previous && ::GetTextMetrics(dc, &metrics) && ::GetTextExtentPoint32(dc, L"A", 1, &advance);
				if(previous) ::SelectObject(dc, previous);
				const bool overflow = contentHeight > area.bottom;
				bool valid = measured && contentHeight > 6 + metrics.tmHeight && expectOverflow == overflow;
				if(valid) {
					lineHeight = metrics.tmHeight;
					const int x = 6 + advance.cx;
					const int size = (std::max)(2L, metrics.tmHeight / 5);
					const int top = (std::min)(static_cast<int>(area.bottom), contentHeight) - 3 - metrics.tmHeight;
					marker = { x - size / 2, top, x + size / 2 + 2, top + size };
				}
				for(int y = 0; y < area.bottom; ++y)
					for(int x = 0; x < area.right; ++x) {
						const COLORREF pixel = ::GetPixel(dc, x, y);
						valid = valid && pixel != CLR_INVALID;
						pixels.push_back(pixel);
					}
				canvas.ReleaseDC();
				return valid;
			};
			const bool initiallyOff = ready && ::SendMessageW(button, BM_GETCHECK, 0, 0) == BST_UNCHECKED;
			bool staged = initiallyOff && !_Settings.ShowSoftHyphens();
			const COLORREF markerColor = ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_HOTLIGHT) :
				(dark ? RGB(120, 215, 255) : RGB(0, 95, 155));
			auto verifyPixels = [&](const RECT& area, bool expectOverflow) {
				std::vector<COLORREF> off, on, offAgain;
				const bool offCaptured = capture(area, expectOverflow, off);
				const bool checked = click(true);
				staged = staged && checked && !_Settings.ShowSoftHyphens();
				const bool onCaptured = capture(area, expectOverflow, on);
				const bool unchecked = click(false);
				staged = staged && unchecked && !_Settings.ShowSoftHyphens();
				const bool offAgainCaptured = capture(area, expectOverflow, offAgain);
				if(!offCaptured || !onCaptured || !offAgainCaptured || !checked || !unchecked || off.size() != on.size() || off != offAgain) return false;
				int changedPixels = 0;
				for(size_t i = 0; i < on.size(); ++i)
					if(off[i] != on[i]) {
						++changedPixels;
						const POINT point = { static_cast<LONG>(i % area.right), static_cast<LONG>(i / area.right) };
						if(on[i] != markerColor || !::PtInRect(&marker, point)) return false;
					}
				return changedPixels >= 3;
			};
			// Give the whole sample room so the unscrolled marker has a fixed position.
			const RECT expanded = { 0, 0, rc.right, rc.bottom * 2 };
			const bool ordinary = verifyPixels(expanded, false);
			append(dark ? "soft-hyphen-preview-dark" : "soft-hyphen-preview-light", initiallyOff && ordinary);
			// Force overflow and check the same marker after scrolling to the bottom.
			const RECT constrained = { 0, 0, (std::min)(rc.right, static_cast<LONG>(lineHeight * 6)), 6 + lineHeight * 2 };
			const bool overflow = lineHeight > 0 && verifyPixels(constrained, true);
			append(dark ? "soft-hyphen-preview-overflow-dark" : "soft-hyphen-preview-overflow-light", overflow);
			append(dark ? "soft-hyphen-staged-dark" : "soft-hyphen-staged-light", staged && page.m_cachedBackgroundLoadCount == initialLoads);
			const bool commitChecked = click(true);
			const bool beforeCommit = !_Settings.ShowSoftHyphens();
			const bool valid = commitChecked && page.Validate();
			if(valid) page.Commit();
			append(dark ? "soft-hyphen-commit-dark" : "soft-hyphen-commit-light", valid && beforeCommit && _Settings.ShowSoftHyphens());
			if(window) page.DestroyWindow();
		}
		_Settings.SetShowSoftHyphens(savedSoftHyphens);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"settings-editor-alpha-runtime"))
	{
		wchar_t directory[MAX_PATH] = {};
		const DWORD directoryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PREVIEW_DIRECTORY", directory, _countof(directory));
		if(directoryLength == 0 || directoryLength >= _countof(directory)) { output.Close(); ::PostQuitMessage(1); return 0; }
		struct AlphaSample { const wchar_t* name; DWORD argb; BYTE alpha; COLORREF color; };
		const AlphaSample samples[] = {
			{ L"transparent", 0x00FF0000, 0, RGB(255, 0, 0) },
			{ L"half", 0x8000FF00, 128, RGB(0, 255, 0) },
			{ L"opaque", 0xFF0000FF, 255, RGB(0, 0, 255) }
		};
		const wchar_t* layouts[] = { L"tile", L"center", L"contain", L"cover" };
		CString paths[_countof(samples)];
		bool imagesSaved = true;
		for(size_t sample = 0; sample < _countof(samples); ++sample)
		{
			paths[sample].Format(L"%s\\alpha-%s.png", directory, samples[sample].name);
			CImage image;
			imagesSaved = imagesSaved && image.Create(1, 1, 32, CImage::createAlphaChannel) != FALSE;
			if(imagesSaved)
			{
				*static_cast<DWORD*>(image.GetPixelAddress(0, 0)) = samples[sample].argb;
				imagesSaved = SUCCEEDED(image.Save(paths[sample]));
			}
		}
		CStringA report("case\tpassed\tactual\texpected\r\n");
		bool allPassed = imagesSaved;
		for(int dark = 0; dark < 2; ++dark)
		{
			ThemeManager::SetSelectedTheme(dark ? INTERFACE_THEME_DARK : INTERFACE_THEME_LIGHT);
			const COLORREF background = dark ? RGB(20, 30, 40) : RGB(240, 230, 220);
			for(size_t layout = 0; layout < _countof(layouts); ++layout)
				for(size_t sample = 0; sample < _countof(samples); ++sample)
				{
					_Settings.SetEditorBackgroundKind(L"custom");
					_Settings.SetEditorBackgroundCustomPath(paths[sample]);
					_Settings.SetEditorBackgroundLayout(layouts[layout]);
					_Settings.SetColorBG(background);
					_Settings.SetColorFG(CLR_DEFAULT);
					CSettingsEditorPage page;
					const HWND window = page.Create(m_hWnd);
					const unsigned int initialLoadCount = page.m_cachedBackgroundLoadCount;
					BOOL handled = FALSE;
					page.m_backgroundLayout.SetCurSel((layout + 1) % _countof(layouts));
					page.OnBackgroundSelectionChanged(0, IDC_EDITOR_BACKGROUND_LAYOUT, NULL, handled);
					page.m_fontSize.SetWindowText(L"14"); page.OnPreviewSettingsChanged(0, 0, NULL, handled);
					page.m_foreground.SetColor(RGB(10, 20, 30)); page.OnPreviewColorChanged(0, NULL, handled);
					const bool cacheReused = initialLoadCount == 1 && page.m_cachedBackgroundLoadCount == initialLoadCount;
					page.m_backgroundLayout.SetCurSel(static_cast<int>(layout));
					page.OnBackgroundSelectionChanged(0, IDC_EDITOR_BACKGROUND_LAYOUT, NULL, handled);
					// Paint the original geometry after exercising a different layout;
					// the cache assertion above is independent of the draw mode.
					page.m_backgroundPreview.m_layout = layouts[layout];
					page.m_backgroundPreview.m_text.Empty();
					RECT rc = {}; page.m_backgroundPreview.GetClientRect(&rc);
					const int width = rc.right - rc.left, height = rc.bottom - rc.top;
					HDC screen = ::GetDC(NULL);
					HDC memory = screen ? ::CreateCompatibleDC(screen) : NULL;
					HBITMAP canvas = screen && width > 0 && height > 0 ? ::CreateCompatibleBitmap(screen, width, height) : NULL;
					COLORREF actual = CLR_INVALID;
					int sampleX = width / 2, sampleY = height / 2;
					if(layout == 1) // A 1px centered image may sit left of the geometric center.
					{
						const UINT dpi = UiMetrics::DpiForWindow(page.m_backgroundPreview);
						const int natural = (std::max)(1, ::MulDiv(1, dpi, 96));
						sampleX = (width - natural) / 2 + natural / 2;
						sampleY = (height - natural) / 2 + natural / 2;
					}
					if(memory != NULL && canvas != NULL)
					{
						HGDIOBJ old = ::SelectObject(memory, canvas);
						page.m_backgroundPreview.PaintPreview(memory, rc);
						actual = ::GetPixel(memory, sampleX, sampleY);
						::SelectObject(memory, old);
					}
					if(canvas != NULL) ::DeleteObject(canvas);
					if(memory != NULL) ::DeleteDC(memory);
					if(screen != NULL) ::ReleaseDC(NULL, screen);
					const BYTE alpha = samples[sample].alpha;
					const COLORREF color = samples[sample].color;
					const COLORREF expected = RGB(
						(GetRValue(color) * alpha + GetRValue(background) * (255 - alpha) + 127) / 255,
						(GetGValue(color) * alpha + GetGValue(background) * (255 - alpha) + 127) / 255,
						(GetBValue(color) * alpha + GetBValue(background) * (255 - alpha) + 127) / 255);
					const bool passed = imagesSaved && window != NULL && cacheReused && page.m_backgroundPreview.m_bitmapHasAlpha && actual != CLR_INVALID &&
						abs(GetRValue(actual) - GetRValue(expected)) <= 3 &&
						abs(GetGValue(actual) - GetGValue(expected)) <= 3 &&
						abs(GetBValue(actual) - GetBValue(expected)) <= 3;
					allPassed = allPassed && passed;
					CStringA row; row.Format("%s-%S-%S\t%d\t%06lx\t%06lx\r\n", dark ? "dark" : "light", layouts[layout],
						samples[sample].name, passed ? 1 : 0, static_cast<unsigned long>(actual), static_cast<unsigned long>(expected));
					report += row;
					if(window != NULL) page.DestroyWindow();
				}
		}
		const CString cachePath = CString(directory) + L"\\alpha-cache-refresh.png";
		auto saveOpaque = [](const CString& path, DWORD argb) {
			CImage image; if(!image.Create(1, 1, 32, CImage::createAlphaChannel)) return false;
			*static_cast<DWORD*>(image.GetPixelAddress(0, 0)) = argb; return SUCCEEDED(image.Save(path));
		};
		bool cacheSaved = saveOpaque(cachePath, 0xFFFF0000);
		WIN32_FILE_ATTRIBUTE_DATA first = {};
		cacheSaved = cacheSaved && ::GetFileAttributesEx(cachePath, GetFileExInfoStandard, &first) != FALSE;
		_Settings.SetEditorBackgroundKind(L"custom"); _Settings.SetEditorBackgroundCustomPath(cachePath);
		_Settings.SetEditorBackgroundLayout(L"tile"); _Settings.SetColorBG(RGB(255, 255, 255)); _Settings.SetColorFG(CLR_DEFAULT);
		CSettingsEditorPage cachePage; const HWND cacheWindow = cachePage.Create(m_hWnd);
		const unsigned int firstLoad = cachePage.m_cachedBackgroundLoadCount;
		BOOL handled = FALSE; cachePage.m_backgroundLayout.SetCurSel(1); cachePage.OnBackgroundSelectionChanged(0, IDC_EDITOR_BACKGROUND_LAYOUT, NULL, handled);
		cachePage.m_fontSize.SetWindowText(L"14"); cachePage.OnPreviewSettingsChanged(0, 0, NULL, handled);
		cachePage.m_foreground.SetColor(RGB(10, 20, 30)); cachePage.OnPreviewColorChanged(0, NULL, handled);
		const bool reused = firstLoad == 1 && cachePage.m_cachedBackgroundLoadCount == firstLoad;
		cacheSaved = cacheSaved && saveOpaque(cachePath, 0xFF0000FF);
		HANDLE file = ::CreateFile(cachePath, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
		if(file != INVALID_HANDLE_VALUE) {
			ULARGE_INTEGER time = {}; time.LowPart = first.ftLastWriteTime.dwLowDateTime; time.HighPart = first.ftLastWriteTime.dwHighDateTime; time.QuadPart += 20000000ULL;
			FILETIME changed = { time.LowPart, time.HighPart }; cacheSaved = cacheSaved && ::SetFileTime(file, NULL, NULL, &changed) != FALSE; ::CloseHandle(file);
		} else cacheSaved = false;
		cachePage.m_backgroundLayout.SetCurSel(0); cachePage.UpdateBackgroundPreview(); cachePage.m_backgroundPreview.m_text.Empty();
		RECT rect = {}; cachePage.m_backgroundPreview.GetClientRect(&rect); const int width = rect.right - rect.left, height = rect.bottom - rect.top;
		HDC screen = ::GetDC(NULL), memory = screen ? ::CreateCompatibleDC(screen) : NULL;
		HBITMAP canvas = screen && width > 0 && height > 0 ? ::CreateCompatibleBitmap(screen, width, height) : NULL; COLORREF actual = CLR_INVALID;
		if(memory && canvas) { HGDIOBJ old = ::SelectObject(memory, canvas); cachePage.m_backgroundPreview.PaintPreview(memory, rect); actual = ::GetPixel(memory, width / 2, height / 2); ::SelectObject(memory, old); }
		if(canvas) ::DeleteObject(canvas); if(memory) ::DeleteDC(memory); if(screen) ::ReleaseDC(NULL, screen);
		const bool reloaded = cacheWindow && cacheSaved && reused && cachePage.m_cachedBackgroundLoadCount == 2 &&
			actual != CLR_INVALID && abs(GetRValue(actual)) <= 3 && abs(GetGValue(actual)) <= 3 && abs(GetBValue(actual) - 255) <= 3;
		allPassed = allPassed && reloaded; CStringA cacheRow; cacheRow.Format("same-path-reload\t%d\t%06lx\t%06lx\r\n", reloaded ? 1 : 0, static_cast<unsigned long>(actual), static_cast<unsigned long>(RGB(0, 0, 255))); report += cacheRow;
		if(cacheWindow) cachePage.DestroyWindow();
		const CString retryPath = CString(directory) + L"\\alpha-cache-retry.png";
		HANDLE damaged = ::CreateFile(retryPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		DWORD damagedBytes = 0; const char invalidPng[] = "not a png";
		const bool damagedWritten = damaged != INVALID_HANDLE_VALUE && ::WriteFile(damaged, invalidPng, sizeof(invalidPng), &damagedBytes, NULL) != FALSE;
		if(damaged != INVALID_HANDLE_VALUE) ::CloseHandle(damaged);
		_Settings.SetEditorBackgroundCustomPath(retryPath);
		CSettingsEditorPage retryPage; const HWND retryWindow = retryPage.Create(m_hWnd);
		const bool firstLoadFailed = damagedWritten && retryPage.m_cachedBackgroundLoadCount == 1 && retryPage.m_cachedBackgroundBitmap == NULL && !retryPage.m_cachedBackgroundValid;
		const bool repaired = saveOpaque(retryPath, 0xFF0000FF);
		retryPage.UpdateBackgroundPreview();
		retryPage.m_backgroundPreview.m_text.Empty();
		RECT retryRect = {}; retryPage.m_backgroundPreview.GetClientRect(&retryRect);
		const int retryWidth = retryRect.right - retryRect.left, retryHeight = retryRect.bottom - retryRect.top;
		HDC retryScreen = ::GetDC(NULL), retryMemory = retryScreen ? ::CreateCompatibleDC(retryScreen) : NULL;
		HBITMAP retryCanvas = retryScreen && retryWidth > 0 && retryHeight > 0 ? ::CreateCompatibleBitmap(retryScreen, retryWidth, retryHeight) : NULL;
		COLORREF retryPixel = CLR_INVALID;
		if(retryMemory && retryCanvas)
		{
			HGDIOBJ old = ::SelectObject(retryMemory, retryCanvas);
			retryPage.m_backgroundPreview.PaintPreview(retryMemory, retryRect);
			retryPixel = ::GetPixel(retryMemory, retryWidth / 2, retryHeight / 2);
			::SelectObject(retryMemory, old);
		}
		if(retryCanvas) ::DeleteObject(retryCanvas); if(retryMemory) ::DeleteDC(retryMemory); if(retryScreen) ::ReleaseDC(NULL, retryScreen);
		const bool retryLoaded = retryWindow && firstLoadFailed && repaired && retryPage.m_cachedBackgroundLoadCount == 2 &&
			retryPage.m_cachedBackgroundBitmap != NULL && retryPage.m_cachedBackgroundHasAlpha && retryPage.m_cachedBackgroundValid &&
			retryPixel != CLR_INVALID && abs(GetRValue(retryPixel)) <= 3 && abs(GetGValue(retryPixel)) <= 3 && abs(GetBValue(retryPixel) - 255) <= 3;
		allPassed = allPassed && retryLoaded; CStringA retryRow; retryRow.Format("same-path-retry-after-failure\t%d\t%06lx\t%06lx\r\n", retryLoaded ? 1 : 0, static_cast<unsigned long>(retryPixel), static_cast<unsigned long>(RGB(0, 0, 255))); report += retryRow;
		if(retryWindow) retryPage.DestroyWindow();
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close(); ::PostQuitMessage(allPassed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"body-theme-runtime"))
	{
		CStringA report("phase\tforeground\tbackground\ttable_dark\tno_important\tstate_ok\tconfigured_fg\tconfigured_bg\ttheme_dark\thigh_contrast\tsame_html\tsame_dirty\tsame_selection\tsame_scroll\tsame_undo\r\n");
		const CString diagnosticPath = CString(AU::_ARGS.source_memory_benchmark_path) + L".diagnostics.txt";
		CStringA diagnostics;
		auto record = [&](const char* phase, const char* details) {
			diagnostics.AppendFormat("phase=%s\n", phase);
			diagnostics += details;
			WritePortableStateTestText(diagnosticPath, diagnostics.GetString());
		};
		auto fail = [&](const char* phase) {
			record(phase, "result=FAIL\n");
			DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
			output.Close(); ::PostQuitMessage(1);
		};
		record("document-interfaces", "");
		MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLElementPtr body(document ? document->body : NULL);
		MSHTML::IHTMLElement2Ptr scrollable(body);
		if(!document || !body || !scrollable) { fail("document-interfaces"); return 0; }
		_Settings.SetEditorBackgroundKind(L"none");
		_Settings.SetColorFG(CLR_DEFAULT); _Settings.SetColorBG(CLR_DEFAULT);
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		m_doc->ApplyConfChanges();
		m_doc->MarkSavePoint();
		MSHTML::IHTMLBodyElementPtr bodyElement(body);
		MSHTML::IHTMLTxtRangePtr selection(bodyElement ? bodyElement->createTextRange() : NULL);
		if(selection && selection->findText(L"Theme target", 0, 0)) selection->select();
		MSHTML::IHTMLTxtRangePtr baselineSelection(selection ? selection->duplicate() : NULL);
		scrollable->scrollTop = 160;
		const long baselineScroll = scrollable->scrollTop;
		const CString baselineHtml(static_cast<LPCWSTR>(body->innerHTML));
		auto bookHtml = [&]() {
			CString result;
			MSHTML::IHTMLElementCollectionPtr divs(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV"));
			for(long index = 0; divs && index < divs->length; ++index) {
				MSHTML::IHTMLElementPtr div(divs->item(_variant_t(index), _variant_t()));
				if(div && CString(static_cast<LPCWSTR>(div->className)).CompareNoCase(L"body") == 0)
					result += static_cast<LPCWSTR>(div->outerHTML);
			}
			return result;
		};
		const CString baselineBook = bookHtml();
		const bool baselineDirty = m_doc->DocChanged();
		OLECMD baselineCommands[] = { { IDM_UNDO, 0 }, { IDM_REDO, 0 } };
		m_doc->m_body.QueryStatus(baselineCommands, _countof(baselineCommands));
		auto append = [&](const char* phase)
		{
			MSHTML::IHTMLElement2Ptr themedBody(body);
			MSHTML::IHTMLCurrentStylePtr bodyStyle(themedBody ? themedBody->currentStyle : NULL);
			CString foreground, background;
			if(bodyStyle)
			{
				_variant_t foregroundValue(bodyStyle->color), backgroundValue(bodyStyle->backgroundColor);
				if(foregroundValue.vt == VT_BSTR && foregroundValue.bstrVal) foreground = foregroundValue.bstrVal;
				if(backgroundValue.vt == VT_BSTR && backgroundValue.bstrVal) background = backgroundValue.bstrVal;
			}
			MSHTML::IHTMLDocument3Ptr document3(document);
			MSHTML::IHTMLElementPtr style(document3 ? document3->getElementById(L"fbe-runtime-dark-table-theme") : NULL);
			MSHTML::IHTMLStyleElementPtr styleElement(style);
			MSHTML::IHTMLStyleSheetPtr sheet(styleElement ? styleElement->styleSheet : NULL);
			const CString tableCss(sheet ? static_cast<LPCWSTR>(sheet->cssText) : L"");
			MSHTML::IHTMLTxtRangePtr currentSelection(document->selection->createRange());
			OLECMD commands[] = { { IDM_UNDO, 0 }, { IDM_REDO, 0 } };
			m_doc->m_body.QueryStatus(commands, _countof(commands));
			const bool sameSelection = baselineSelection && currentSelection &&
				baselineSelection->compareEndPoints(L"StartToStart", currentSelection) == 0 &&
				baselineSelection->compareEndPoints(L"EndToEnd", currentSelection) == 0;
			const bool sameHtml = baselineHtml == CString(static_cast<LPCWSTR>(body->innerHTML));
			const bool sameDirty = baselineDirty == m_doc->DocChanged();
			const bool sameScroll = baselineScroll == scrollable->scrollTop;
			const bool sameUndo = baselineCommands[0].cmdf == commands[0].cmdf && baselineCommands[1].cmdf == commands[1].cmdf;
			const bool stateOk = sameHtml && sameDirty && sameSelection && sameScroll && sameUndo;
			CStringA foregroundUtf8(CW2A(foreground, CP_UTF8)), backgroundUtf8(CW2A(background, CP_UTF8));
			CStringA row; row.Format("%s\t%s\t%s\t%d\t%d\t%d\t%lu\t%lu\t%d\t%d\t%d\t%d\t%d\t%d\t%d\r\n", phase,
				foregroundUtf8.GetString(), backgroundUtf8.GetString(), tableCss.IsEmpty() ? 0 : 1,
				tableCss.Find(L"!important") < 0 ? 1 : 0, stateOk ? 1 : 0,
				static_cast<unsigned long>(_Settings.GetColorFG()), static_cast<unsigned long>(_Settings.GetColorBG()),
				ThemeManager::IsDark() ? 1 : 0, ThemeManager::IsHighContrast() ? 1 : 0,
				sameHtml ? 1 : 0, sameDirty ? 1 : 0, sameSelection ? 1 : 0, sameScroll ? 1 : 0, sameUndo ? 1 : 0);
			report += row;
		};
		record("theme-invariants", "");
		append("light-auto");
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); append("dark-auto");
		_Settings.SetColorFG(RGB(0, 0, 0)); _Settings.SetColorBG(RGB(255, 255, 255));
		m_doc->ApplyConfChanges(); append("dark-ui-light-body");
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		_Settings.SetColorFG(RGB(255, 255, 255)); _Settings.SetColorBG(RGB(20, 20, 20));
		m_doc->ApplyConfChanges(); append("light-ui-dark-body");
		_Settings.SetColorFG(CLR_DEFAULT); _Settings.SetColorBG(CLR_DEFAULT);
		m_doc->ApplyConfChanges(); append("light-auto-again");
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		_Settings.SetColorFG(RGB(0, 0, 0)); _Settings.SetColorBG(RGB(255, 255, 255));
		m_doc->ApplyConfChanges(); append("dark-explicit-again");
		bool namedPalettesApplied = true;
		auto applyNamed = [&](InterfacePalette palette, const char* phase) {
			const bool applied = ThemeManager::SetNamedPalette(palette);
			CStringA detail; detail.Format("applied=%d\n", applied);
			record(phase, detail);
			namedPalettesApplied = applied && namedPalettesApplied;
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
			append(phase);
		};
		applyNamed(INTERFACE_PALETTE_SEPIA, "named-sepia");
		applyNamed(INTERFACE_PALETTE_CATPPUCCIN_LATTE, "named-latte");
		if(ThemeManager::IsDarkModeSupported()) applyNamed(INTERFACE_PALETTE_GRAPHITE, "named-graphite");
		ThemeManager::CustomPalette customPalette;
		customPalette.id = L"document-invariant"; customPalette.name = L"Document invariant";
		customPalette.base = ThemeManager::CustomPaletteBase::Light;
		customPalette.present[THEME_COLOR_WINDOW] = true; customPalette.colors[THEME_COLOR_WINDOW] = RGB(236, 230, 218);
		namedPalettesApplied = ThemeManager::SetCustomPalette(customPalette) && namedPalettesApplied;
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); append("named-custom");
		if(!namedPalettesApplied) { fail("named-palettes"); return 0; }
		// Test the combined icon-size and palette changes against real document
		// edits, comparing the book DOM before and after both Undo and Redo.
		struct AppearanceUndoCase { int mainSize; int scriptSize; InterfacePalette palette; bool custom; const char* name; };
		const AppearanceUndoCase appearanceCases[] = {
			{ 16, 32, INTERFACE_PALETTE_CLASSIC, false, "light-16-32" },
			{ 32, 16, INTERFACE_PALETTE_GRAPHITE, false, "dark-32-16" },
			{ 24, 20, INTERFACE_PALETTE_SEPIA, false, "sepia-24-20" },
			{ 32, 32, INTERFACE_PALETTE_CLASSIC, true, "custom-32-32" }
		};
		const int previousMainSize = _Settings.GetMainToolbarIconSize(), previousScriptSize = _Settings.GetScriptIconSize();
		CStringA appearanceReport;
		appearanceReport.AppendFormat("interface-language=%lu\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()));
		bool appearanceUndoOk = true;
		for(const auto& test : appearanceCases) {
			if(test.palette == INTERFACE_PALETTE_GRAPHITE && !ThemeManager::IsDarkModeSupported()) {
				appearanceReport.AppendFormat("%s=unsupported\n", test.name); continue;
			}
			record(test.name, "stage=edit\n");
			const CString beforeEdit = bookHtml();
			MSHTML::IHTMLTxtRangePtr range(bodyElement->createTextRange());
			if(!range || !range->findText(L"Theme target", 0, 0)) {
				appearanceReport.AppendFormat("%s=0\n", test.name);
				record(test.name, "find-range=0\n"); appearanceUndoOk = false; break;
			}
			m_doc->m_body.BeginUndoUnit(L"Combined appearance edit");
			try { range->text = L"Matrix target"; }
			catch (...) { m_doc->m_body.EndUndoUnit(); throw; }
			m_doc->m_body.EndUndoUnit();
			const CString afterEdit = bookHtml();
			_Settings.SetMainToolbarIconSize(test.mainSize); _Settings.SetScriptIconSize(test.scriptSize);
			const bool paletteOk = test.custom ? ThemeManager::SetCustomPalette(customPalette) : ThemeManager::SetNamedPalette(test.palette);
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
			const bool mainOk = RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_hWnd));
			const bool scriptsOk = ApplyScriptIconSize();
			const bool preserved = beforeEdit != afterEdit && m_doc->DocChanged() && bookHtml() == afterEdit;
			m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
			const bool undoOk = bookHtml() == beforeEdit;
			m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
			const bool redoOk = bookHtml() == afterEdit;
			m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
			const bool resetOk = bookHtml() == beforeEdit;
			const bool caseOk = paletteOk && mainOk && scriptsOk && preserved && undoOk && redoOk && resetOk;
			appearanceReport.AppendFormat("%s=%d\n", test.name, caseOk); appearanceUndoOk = caseOk && appearanceUndoOk;
			CStringA detail;
			detail.Format("palette=%d main-icons=%d script-icons=%d preserved=%d undo=%d redo=%d reset=%d\n",
				paletteOk, mainOk, scriptsOk, preserved, undoOk, redoOk, resetOk);
			record(test.name, detail);
		}
		_Settings.SetMainToolbarIconSize(previousMainSize); _Settings.SetScriptIconSize(previousScriptSize);
		const bool restoredIcons = RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_hWnd)) && ApplyScriptIconSize();
		appearanceUndoOk = restoredIcons && appearanceUndoOk;
		record("appearance-icons-restored", restoredIcons ? "restored=1\n" : "restored=0\n");
		const CString appearanceReportPath = CString(AU::_ARGS.source_memory_benchmark_path) + L".appearance";
		WritePortableStateTestText(appearanceReportPath, appearanceReport);
		if(!appearanceUndoOk) { fail("combined-appearance-undo"); return 0; }
		// The undo stack must still operate on the document after a palette switch.
		record("theme-edit", "");
		MSHTML::IHTMLTxtRangePtr edit(bodyElement->createTextRange());
		if(!edit || !edit->findText(L"Theme target", 0, 0)) { fail("theme-edit-range"); return 0; }
		m_doc->m_body.BeginUndoUnit(L"Theme invariant edit");
		try { edit->text = L"Edited target"; }
		catch (...) { m_doc->m_body.EndUndoUnit(); throw; }
		m_doc->m_body.EndUndoUnit();
		const CString editedBeforePalette(static_cast<LPCWSTR>(body->innerHTML));
		const bool editDirty = m_doc->DocChanged();
		const bool restoredPalette = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool editPreserved = editDirty && m_doc->DocChanged() && editedBeforePalette == CString(static_cast<LPCWSTR>(body->innerHTML));
		m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		const bool undoRestored = baselineHtml == CString(static_cast<LPCWSTR>(body->innerHTML));
		m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
		const bool redoRestored = editedBeforePalette == CString(static_cast<LPCWSTR>(body->innerHTML));
		CStringA editDetail;
		editDetail.Format("palette=%d preserved=%d undo=%d redo=%d\n", restoredPalette, editPreserved, undoRestored, redoRestored);
		record("theme-edit-undo", editDetail);
		if(!restoredPalette || !editPreserved || !undoRestored || !redoRestored) { fail("theme-edit-undo"); return 0; }
		// A later palette switch must not accidentally acknowledge a real edit.
		const CString editedHtml(static_cast<LPCWSTR>(body->innerHTML));
		const CString editedBook = bookHtml();
		const bool dirtyBeforeTheme = m_doc->DocChanged();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		if(!dirtyBeforeTheme || !m_doc->DocChanged() ||
			editedHtml != CString(static_cast<LPCWSTR>(body->innerHTML)))
		{
			fail("theme-after-edit"); return 0;
		}
		record("toolbar-commands", "");
		// Send mouse messages to the actual toolbar, not directly to the frame's command handler.
		CStringA toolbarDetails;
		auto clickToolbar = [&](UINT command) {
			OnIdle();
			const int index = m_CmdToolbar.CommandToIndex(command);
			RECT button = {}, client = {};
			bool buttonRead = index >= 0 && m_CmdToolbar.GetItemRect(index, &button);
			bool clientRead = m_CmdToolbar.GetClientRect(&client) != FALSE;
			if (buttonRead && clientRead && button.right > client.right) {
				// The hosted work area can be narrower than the 32-pixel toolbar.
				// Size the disposable frame to the measured shortfall and lay out its band.
				if (IsZoomed()) ShowWindow(SW_RESTORE);
				UpdateLayout();
				RECT frame = {};
				if (GetWindowRect(&frame) && m_CmdToolbar.GetItemRect(index, &button) &&
					m_CmdToolbar.GetClientRect(&client) && button.right > client.right) {
					const LONG width = frame.right - frame.left + button.right - client.right;
					::SetWindowPos(m_hWnd, nullptr, 0, 0, width, frame.bottom - frame.top,
						SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
					for (UINT band = 0; band < m_rebar.GetBandCount(); ++band) {
						REBARBANDINFO info = {};
						info.cbSize = sizeof(info);
						info.fMask = RBBIM_CHILD;
						if (m_rebar.GetBandInfo(band, &info) && info.hwndChild == m_CmdToolbar) {
							m_rebar.SendMessage(RB_MAXIMIZEBAND, band, FALSE);
							break;
						}
					}
					UpdateLayout();
				}
				buttonRead = m_CmdToolbar.GetItemRect(index, &button);
				clientRead = m_CmdToolbar.GetClientRect(&client) != FALSE;
				OnIdle();
			}
			const LRESULT state = m_CmdToolbar.SendMessage(TB_GETSTATE, command, 0);
			if(!buttonRead || !clientRead ||
				button.left < client.left || button.top < client.top || button.right > client.right || button.bottom > client.bottom ||
				(state & TBSTATE_ENABLED) == 0) {
				CStringA detail;
				detail.Format("toolbar-click-rejected command=%u index=%d state=%ld button-read=%d client-read=%d "
					"button=(%ld,%ld,%ld,%ld) client=(%ld,%ld,%ld,%ld) dpi=%u maximized=%d\n",
					command, index, static_cast<long>(state), buttonRead, clientRead,
					button.left, button.top, button.right, button.bottom,
					client.left, client.top, client.right, client.bottom, UiMetrics::DpiForWindow(m_hWnd), IsZoomed());
				toolbarDetails += detail;
				return false;
			}
			const LPARAM point = MAKELPARAM((button.left + button.right) / 2, (button.top + button.bottom) / 2);
			m_CmdToolbar.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, point);
			m_CmdToolbar.SendMessage(WM_LBUTTONUP, 0, point);
			return true;
		};
		FB::Doc* const toolbarDocument = m_doc;
		bool toolbarCommands = true;
		_Settings.SetMainToolbarIconSize(32);
		const bool undoToolbarRebuilt = RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_hWnd));
		ShowWindow(SW_MAXIMIZE);
		if (!IsZoomed()) {
			// A frame on the hosted desktop can stay at its restored size.
			// Give the toolbar the monitor work area before checking click geometry.
			MONITORINFO monitor = {};
			monitor.cbSize = sizeof(monitor);
			if (!::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor) ||
				!::SetWindowPos(m_hWnd, nullptr, monitor.rcWork.left, monitor.rcWork.top,
					monitor.rcWork.right - monitor.rcWork.left, monitor.rcWork.bottom - monitor.rcWork.top,
					SWP_NOZORDER | SWP_NOACTIVATE)) {
				fail("toolbar-work-area"); return 0;
			}
		}
		UpdateLayout(); m_doc->m_body.SetFocus();
		InvalidateUi(UiDirtySelection | UiDirtyDocument | UiDirtyToolbar); OnIdle();
		const HWND toolbarTestFocus = ::GetFocus();
		const bool focusReady = toolbarTestFocus && (toolbarTestFocus == m_doc->m_body.m_hWnd || ::IsChild(m_doc->m_body.m_hWnd, toolbarTestFocus));
		auto pumpToolbar = [&]() {
			const ULONGLONG until = ::GetTickCount64() + 100;
			while(::GetTickCount64() < until) {
				MSG message = {};
				while(::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessageW(&message); }
				::Sleep(1);
			}
			OnIdle();
		};
		const bool undoClicked = clickToolbar(ID_EDIT_UNDO); pumpToolbar();
		const CString afterToolbarUndo(static_cast<LPCWSTR>(body->innerHTML));
		const CString bookAfterToolbarUndo = bookHtml();
		// MSHTML reports the new Redo state after processing the Undo notification.
		const ULONGLONG redoDeadline = ::GetTickCount64() + 3000;
		while ((m_CmdToolbar.SendMessage(TB_GETSTATE, ID_EDIT_REDO, 0) & TBSTATE_ENABLED) == 0 &&
			::GetTickCount64() < redoDeadline) {
			pumpToolbar();
		}
		const bool redoClicked = clickToolbar(ID_EDIT_REDO);
		if (!redoClicked) {
			// Compare the toolbar with MSHTML before pumping messages or invoking another command.
			const LRESULT toolbarState = m_CmdToolbar.SendMessage(TB_GETSTATE, ID_EDIT_REDO, 0);
			const unsigned int uiDirty = m_ui_dirty;
			OLECMD redoStatus = {IDM_REDO, 0};
			m_doc->m_body.QueryStatus(&redoStatus, 1);
			CStringA redoDetail;
			redoDetail.Format("redo-toolbar-state=%ld redo-mshtml-flags=0x%08lx ui-dirty=0x%08x\n",
				static_cast<long>(toolbarState), redoStatus.cmdf, uiDirty);
			toolbarDetails += redoDetail;
		}
		pumpToolbar();
		const CString afterToolbarRedo(static_cast<LPCWSTR>(body->innerHTML));
		const CString bookAfterToolbarRedo = bookHtml();
		const bool toolbarUndoRestored = !baselineBook.IsEmpty() && baselineBook == bookAfterToolbarUndo;
		const bool toolbarRedoRestored = !editedBook.IsEmpty() && editedBook == bookAfterToolbarRedo;
		toolbarCommands = undoToolbarRebuilt && focusReady && undoClicked && redoClicked && toolbarUndoRestored && toolbarRedoRestored;
		const CString beforeSavePath = m_doc->m_filename + L".before-save";
		const bool snapshotSaved = !m_doc->m_filename.IsEmpty() && ::CopyFileW(m_doc->m_filename, beforeSavePath, FALSE) != FALSE;
		const bool dirtyBeforeSave = m_doc->DocChanged();
		const bool saveClicked = clickToolbar(ID_FILE_SAVE); pumpToolbar();
		const bool savedClean = !m_doc->DocChanged() && m_doc == toolbarDocument;
		toolbarCommands = snapshotSaved && dirtyBeforeSave && saveClicked && savedClean && toolbarCommands;
		CStringA undoDetail; undoDetail.Format("undo-click=%d undo-state=%d redo-click=%d redo-state=%d focus-in-body=%d\n", undoClicked, toolbarUndoRestored, redoClicked, toolbarRedoRestored,
			::GetFocus() == m_doc->m_body.m_hWnd || ::IsChild(m_doc->m_body.m_hWnd, ::GetFocus()));
		toolbarDetails += undoDetail;
		CStringA saveDetail; saveDetail.Format("snapshot=%d dirty-before-save=%d save-click=%d saved-clean=%d\n", snapshotSaved, dirtyBeforeSave, saveClicked, savedClean); toolbarDetails += saveDetail;
		if(!toolbarCommands) {
			toolbarDetails += "baseline="; toolbarDetails += CStringA(CW2A(baselineHtml, CP_UTF8));
			toolbarDetails += "\nafter-undo="; toolbarDetails += CStringA(CW2A(afterToolbarUndo, CP_UTF8));
			toolbarDetails += "\nedited="; toolbarDetails += CStringA(CW2A(editedHtml, CP_UTF8));
			toolbarDetails += "\nafter-redo="; toolbarDetails += CStringA(CW2A(afterToolbarRedo, CP_UTF8)); toolbarDetails += "\n";
		}
		for(int size : {16, 20, 24, 32}) {
			_Settings.SetMainToolbarIconSize(size);
			const bool rebuilt = RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_hWnd));
			UpdateLayout();
			const bool findClicked = clickToolbar(ID_EDIT_FIND);
			const bool findOpened = m_doc->m_body.m_find_dlg && m_doc->m_body.m_find_dlg->IsValid();
			if(findOpened) m_doc->m_body.CloseFindDialog(m_doc->m_body.m_find_dlg);
			const bool sourceClicked = clickToolbar(ID_VIEW_SOURCE);
			const bool sourceOpened = m_editor_view_state.Current() == SOURCE;
			const bool bodyClicked = clickToolbar(ID_VIEW_BODY);
			const bool bodyOpened = m_editor_view_state.Current() == BODY;
			CStringA detail; detail.Format("size=%d rebuilt=%d find-click=%d find-open=%d source-click=%d source-open=%d body-click=%d body-open=%d\n", size, rebuilt, findClicked, findOpened, sourceClicked, sourceOpened, bodyClicked, bodyOpened); toolbarDetails += detail;
			toolbarCommands = rebuilt && findClicked && findOpened && sourceClicked && sourceOpened && bodyClicked && bodyOpened && m_doc == toolbarDocument && toolbarCommands;
		}
		const CString secondBook = m_doc->m_filename + L".open.fb2";
		auto& openProbe = FileCloseSaveDialogProbe::Current();
		openProbe.active = true; openProbe.ready = false; openProbe.target = secondBook;
		static bool openSubmitted = false; openSubmitted = false;
		const UINT_PTR openTimer = ::SetTimer(NULL, 0, 30, [](HWND, UINT, UINT_PTR, DWORD) {
			if(!openSubmitted && FileCloseSaveDialogProbe::Current().ready.load()) {
				const HWND dialog = ModernFileDialog::DialogWindowOnThread();
				const HWND button = dialog ? ::GetDlgItem(dialog, IDOK) : NULL;
				if(button && ::IsWindowVisible(dialog)) { openSubmitted = true; ::PostMessageW(button, BM_CLICK, 0, 0); }
			}
		});
		const bool cleanBeforeOpen = !DocChanged();
		const bool openClicked = openTimer && cleanBeforeOpen && clickToolbar(ID_FILE_OPEN);
		if(openTimer) ::KillTimer(NULL, openTimer);
		const bool openReady = openProbe.ready.load(); openProbe.active = false; openProbe.target.Empty();
		const bool secondOpened = openClicked && openReady && openSubmitted && m_doc && m_doc->m_filename.CompareNoCase(secondBook) == 0 &&
			CString(static_cast<LPCWSTR>(m_doc->m_body.Document()->body->innerText)).Find(L"Opened second paragraph 1.") >= 0;
		CStringA openDetail; openDetail.Format("open-clean=%d click=%d ready=%d submitted=%d opened=%d\n", cleanBeforeOpen, openClicked, openReady, openSubmitted, secondOpened); toolbarDetails += openDetail;
		toolbarCommands = secondOpened && toolbarCommands;
		record("toolbar-commands", toolbarDetails);
		if(!toolbarCommands) { record("toolbar-commands", "result=FAIL\n"); DWORD detailWritten = 0; output.Write(toolbarDetails, static_cast<DWORD>(toolbarDetails.GetLength()), &detailWritten); output.Close(); ::PostQuitMessage(1); return 0; }
		record("complete", "result=PASS\n");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"editor-background-runtime"))
	{
		StartupTrace::AppendTestStartupBreadcrumb("scenario-enter");
		CStringA header("phase\timage\tcss_url\trepeat\tposition\tsize\tattachment\tmodified\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		auto backgroundPathFromEnvironment = [](const wchar_t* name) -> CString
		{
			wchar_t value[1024] = {};
			const DWORD length = ::GetEnvironmentVariable(name, value, _countof(value));
			return length && length < _countof(value) ? CString(value) : CString();
		};
		auto appendBackgroundPhase = [&](const char* phase)
		{
			MSHTML::IHTMLStylePtr style(m_doc->m_body.Document() ? MSHTML::IHTMLStylePtr(m_doc->m_body.Document()->body->style) : MSHTML::IHTMLStylePtr());
			CString image, repeat, position, attachment, cssText, size(L"auto");
			CString cssUrl;
			if(style) {
				image = static_cast<LPCWSTR>(style->backgroundImage); repeat = static_cast<LPCWSTR>(style->backgroundRepeat);
				position = static_cast<LPCWSTR>(style->backgroundPosition); attachment = static_cast<LPCWSTR>(style->backgroundAttachment);
				cssText = static_cast<LPCWSTR>(style->cssText);
				if(cssText.Find(L"background-size: contain") >= 0) size = L"contain";
				else if(cssText.Find(L"background-size: cover") >= 0) size = L"cover";
				else { _variant_t sizeAttribute(style->getAttribute(L"background-size", 0)); if(sizeAttribute.vt == VT_BSTR && sizeAttribute.bstrVal) size = sizeAttribute.bstrVal; }
			}
			CString path;
			if(_Settings.GetEditorBackgroundKind() == L"builtin") EditorBackgrounds::ResolveBuiltIn(_Settings.GetEditorBackgroundId(), path);
			else if(_Settings.GetEditorBackgroundKind() == L"custom") path = _Settings.GetEditorBackgroundCustomPath();
			if(!path.IsEmpty()) { const CString uri = U::UrlFromPath(path); if(!uri.IsEmpty()) cssUrl.Format(L"url(\"%s\")", static_cast<LPCWSTR>(uri)); }
			CStringA imageA(CW2A(image, CP_UTF8)), repeatA(CW2A(repeat, CP_UTF8)), positionA(CW2A(position, CP_UTF8));
			CStringA cssUrlA(CW2A(cssUrl, CP_UTF8)), sizeA(CW2A(size, CP_UTF8)), attachmentA(CW2A(attachment, CP_UTF8));
			CStringA row; row.Format("%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\r\n", phase,
				imageA.GetString(), cssUrlA.GetString(), repeatA.GetString(), positionA.GetString(), sizeA.GetString(), attachmentA.GetString(), m_doc->DocChanged() ? 1 : 0);
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		// The command-line fixture has completed its initial MSHTML load before
		// this scenario runs.  Establish that loaded document as the baseline so
		// every following assertion measures only the UI-only background change.
		m_doc->MarkSavePoint();
		_Settings.SetEditorBackgroundKind(L"none"); _Settings.SetEditorBackgroundId(CString()); _Settings.SetEditorBackgroundCustomPath(CString()); _Settings.SetEditorBackgroundLayout(L"tile");
		StartupTrace::AppendTestStartupBreadcrumb("none-start"); m_doc->ApplyConfChanges(); appendBackgroundPhase("none"); StartupTrace::AppendTestStartupBreadcrumb("none-complete");
		_Settings.SetEditorBackgroundKind(L"builtin"); _Settings.SetEditorBackgroundId(L"01_clean_white"); _Settings.SetEditorBackgroundLayout(L"tile");
		StartupTrace::AppendTestStartupBreadcrumb("builtin-tile-start"); m_doc->ApplyConfChanges(); appendBackgroundPhase("builtin-tile"); StartupTrace::AppendTestStartupBreadcrumb("builtin-tile-complete");
		for(const wchar_t* layout : { L"center", L"contain", L"cover" }) {
			_Settings.SetEditorBackgroundLayout(layout); m_doc->ApplyConfChanges();
			if(wcscmp(layout, L"center") == 0) { appendBackgroundPhase("builtin-center"); StartupTrace::AppendTestStartupBreadcrumb("builtin-center-complete"); }
			else if(wcscmp(layout, L"contain") == 0) { appendBackgroundPhase("builtin-contain"); StartupTrace::AppendTestStartupBreadcrumb("builtin-contain-complete"); }
			else { appendBackgroundPhase("builtin-cover"); StartupTrace::AppendTestStartupBreadcrumb("builtin-cover-complete"); }
		}
		StartupTrace::AppendTestStartupBreadcrumb("source-view-start"); ShowView(SOURCE); StartupTrace::AppendTestStartupBreadcrumb("source-view-complete"); StartupTrace::AppendTestStartupBreadcrumb("body-view-start"); ShowView(BODY); StartupTrace::AppendTestStartupBreadcrumb("body-view-complete");
		// Source-to-Body recreates the MSHTML document in this test harness.  Its
		// freshly loaded version is the baseline before checking that UI-only
		// background changes leave the document clean.
		m_doc->MarkSavePoint();
		m_doc->ApplyConfChanges(); appendBackgroundPhase("builtin-after-view-recreate"); StartupTrace::AppendTestStartupBreadcrumb("view-recreate-complete");
		_Settings.SetEditorBackgroundId(L"unknown-background"); m_doc->ApplyConfChanges(); appendBackgroundPhase("unknown-builtin"); StartupTrace::AppendTestStartupBreadcrumb("unknown-builtin-complete");
		_Settings.SetEditorBackgroundKind(L"custom"); _Settings.SetEditorBackgroundCustomPath(backgroundPathFromEnvironment(L"FBE_NEXT_TEST_BACKGROUND_MISSING_PATH")); m_doc->ApplyConfChanges(); appendBackgroundPhase("missing-custom"); StartupTrace::AppendTestStartupBreadcrumb("missing-custom-complete");
		_Settings.SetEditorBackgroundCustomPath(backgroundPathFromEnvironment(L"FBE_NEXT_TEST_BACKGROUND_PATH")); _Settings.SetEditorBackgroundLayout(L"contain"); m_doc->ApplyConfChanges(); appendBackgroundPhase("custom"); StartupTrace::AppendTestStartupBreadcrumb("custom-complete");
		_Settings.SetEditorBackgroundKind(L"builtin"); _Settings.SetEditorBackgroundId(L"01_clean_white"); _Settings.SetEditorBackgroundLayout(L"tile"); m_doc->ApplyConfChanges(); appendBackgroundPhase("before-save"); StartupTrace::AppendTestStartupBreadcrumb("before-save");
		StartupTrace::AppendTestStartupBreadcrumb("save-start");
		if(!m_doc->Save()) {
			CString saveFailure;
			saveFailure.Format(L"editor background runtime save failed; name-valid=%d", m_doc->m_namevalid ? 1 : 0);
			StartupTrace::HResult(L"test", L"TST202", m_doc->GetLastSaveError(), saveFailure);
			CStringA savePhase;
			savePhase.Format("save-failed-hr-0x%08lX", static_cast<unsigned long>(m_doc->GetLastSaveError()));
			appendBackgroundPhase(savePhase);
			StartupTrace::AppendTestStartupBreadcrumb(m_doc->m_namevalid ? "save-failed" : "save-failed-name-invalid");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		StartupTrace::AppendTestStartupBreadcrumb("save-complete");
		appendBackgroundPhase("after-save"); output.Flush(); StartupTrace::AppendTestStartupBreadcrumb("after-save"); StartupTrace::AppendTestStartupBreadcrumb("report-flush"); output.Close(); StartupTrace::AppendTestStartupBreadcrumb("report-closed"); StartupTrace::AppendTestStartupBreadcrumb("shutdown-requested"); ::PostQuitMessage(0); StartupTrace::AppendTestStartupBreadcrumb("shutdown-quit-posted"); return 0;
	}
	if (IsFbeTestScenario(L"structural-trace-contract"))
	{
		wchar_t tracePath[MAX_PATH] = {};
		const DWORD traceLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_TRACE", tracePath, _countof(tracePath));
		FbeStructure::StructuralTrace trace(traceLength ? tracePath : nullptr, L"cite\ttrace", L"case\r\ntrace");
		trace.Before(L"phase\tone", L"TAB\tCR\rLF\n");
		trace.After(L"phase-two", L"complete");
		trace.Hr(L"failed-write", E_ACCESSDENIED, L"denied");
		CStringA row; row.Format("enabled\twrite_failed\tlast_error\tresult\r\n%d\t%d\t0x%08lX\tpass\r\n", trace.IsEnabled() ? 1 : 0, trace.HasWriteFailure() ? 1 : 0, static_cast<unsigned long>(trace.LastError()));
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(0); return 0;
	}
	if (IsFbeTestScenario(L"cite-poem-undo"))
	{
		wchar_t operation[16] = {};
		wchar_t target[16] = {};
		wchar_t selectionMode[16] = {};
		wchar_t tracePath[MAX_PATH] = {};
		wchar_t traceCase[64] = {};
		wchar_t route[16] = {}, citePoemFault[32] = {};
		const DWORD operationLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_OPERATION", operation, _countof(operation));
		const DWORD targetLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_TARGET", target, _countof(target));
		const DWORD selectionModeLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_SELECTION_MODE", selectionMode, _countof(selectionMode));
		const DWORD traceLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_TRACE", tracePath, _countof(tracePath));
		const DWORD traceCaseLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_CASE", traceCase, _countof(traceCase));
		const DWORD routeLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_ROUTE", route, _countof(route));
		const DWORD citePoemFaultLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_CITE_POEM_FAULT", citePoemFault, _countof(citePoemFault));
		const bool cite = operationLength == 4 && wcscmp(operation, L"cite") == 0;
		const bool poem = operationLength == 4 && wcscmp(operation, L"poem") == 0;
		const wchar_t* targetClass = targetLength ? target : L"section";
		const CStringA targetName((CW2A(targetClass)));
		const bool selectCaret = selectionModeLength == 5 && wcscmp(selectionMode, L"caret") == 0;
		const CStringA selectionName(selectCaret ? "caret" : "selected");
		const bool repeat = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_STRUCTURE_REPEAT", nullptr, 0) != 0;
		const bool viaWrapper = routeLength == 7 && wcscmp(route, L"wrapper") == 0;
		const bool viaCommand = routeLength == 7 && wcscmp(route, L"command") == 0;
		CStringA header("operation\ttarget\tselection_mode\tselection_collapsed\tselection_text_utf16\tselection_html_utf16\tselection_parent_utf16\tselection_start_to_first_start\tselection_end_to_first_end\tcheck_allowed\tbefore_equals_undo\tafter_equals_redo\tsequential_cycle\tbefore_paragraphs\tafter_cites\tafter_poems\tafter_stanzas\tpoem_text_utf16\tempty_divs\tempty_paragraphs\tempty_stanzas\tundo_validated\tundo_saved\tfault_recovery\tsaved\tresult\tcheck_status\tapply_status\thresult\tdocument_changed\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		auto writeFailure = [&](const char* reason)
		{
			CStringA row; row.Format("%s\t%s\t%s\t0\t-\t-\t-\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t-\t0\t0\t0\t0\t0\t0\t0\t%s\r\n", cite ? "cite" : poem ? "poem" : "unknown", (LPCSTR)targetName, (LPCSTR)selectionName, reason);
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); ::PostQuitMessage(1);
		};
		if (!cite && !poem) { writeFailure("invalid-operation"); return 0; }
		MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
		MSHTML::IHTMLElementCollectionPtr divs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr container;
		for (long index = 0; divs && index < divs->length; ++index) {
			MSHTML::IHTMLElementPtr div(divs->item(_variant_t(index), _variant_t()));
			if (div && U::scmp(div->className, targetClass) == 0) { container = div; break; }
		}
		MSHTML::IHTMLElementCollectionPtr paragraphs(container ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(container)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		if (!body || !container || !paragraphs || paragraphs->length == 0) { writeFailure("missing-paragraph"); return 0; }
		MSHTML::IHTMLElementPtr first(paragraphs->item(_variant_t(0L), _variant_t()));
		MSHTML::IHTMLElementPtr last(paragraphs->item(_variant_t(paragraphs->length - 1), _variant_t()));
		// Select from the first sibling paragraph into the final verse, leaving
		// a later ordinary paragraph outside the selection as a capture oracle.
		if (wcscmp(selectionMode, L"end-in-poem") == 0 && paragraphs->length >= 3)
			last = MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(paragraphs->length - 2), _variant_t()));
		if (wcscmp(selectionMode, L"mid-in-poem") == 0 && paragraphs->length >= 4)
			last = MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(paragraphs->length - 3), _variant_t()));
		if (wcscmp(selectionMode, L"poem-first-only") == 0) last = first;
		MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
		MSHTML::IHTMLTxtRangePtr rangeEnd(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
		if (!first || !last || !range || !rangeEnd) { writeFailure("selection-create"); return 0; }
		m_doc->m_body.SetFocus();
		range->moveToElementText(first); range->collapse(VARIANT_TRUE);
		// Keep the caret inside an empty P.  Moving one character from its start
		// makes MSHTML place the range after the P, in an editor-owned DIV.
		if (!CString((const wchar_t*)first->innerText).IsEmpty())
			range->move(L"character", 1);
		if (!selectCaret) {
			rangeEnd->moveToElementText(last);
			rangeEnd->collapse(VARIANT_FALSE); rangeEnd->move(L"character", -1);
			// Both boundaries must be inside their P elements. MSHTML otherwise
			// reports the enclosing DIV as parentElement(), and
			// The structural editor rejects this selection.
			range->setEndPoint(L"EndToEnd", rangeEnd);
		}
		auto utf16Summary = [](const CString& value) -> CStringA
		{
			if (value.IsEmpty()) return CStringA("-");
			CStringA summary;
			for (int index = 0; index < value.GetLength(); ++index) {
				if (index) summary += ',';
				CStringA codeUnit; codeUnit.Format("%04X", static_cast<unsigned int>(static_cast<unsigned short>(value[index])));
				summary += codeUnit;
			}
			return summary;
		};
		const CString selectionText((const wchar_t*)range->text), selectionHtml((const wchar_t*)range->htmlText);
		const bool selectionCollapsed = range->compareEndPoints(L"StartToEnd", range) == 0;
		MSHTML::IHTMLTxtRangePtr firstRange(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
		firstRange->moveToElementText(first);
		MSHTML::IHTMLElementPtr selectionParent(range->parentElement());
		CString selectionParentText = selectionParent ? CString((const wchar_t*)selectionParent->tagName) + L":" + CString((const wchar_t*)selectionParent->className) : CString(L"-");
		const long selectionStartToFirstStart = range->compareEndPoints(L"StartToStart", firstRange);
		const long selectionEndToFirstEnd = range->compareEndPoints(L"EndToEnd", firstRange);
		const CStringA selectionTextSummary(utf16Summary(selectionText)), selectionHtmlSummary(utf16Summary(selectionHtml));
		const CStringA selectionParentSummary(utf16Summary(selectionParentText));
		range->select();
		auto countEmpty = [&](const wchar_t* tagName, const wchar_t* className = nullptr) -> long
		{
			long count = 0;
			MSHTML::IHTMLElementCollectionPtr elements(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(tagName));
			for (long index = 0; elements && index < elements->length; ++index) {
				MSHTML::IHTMLElementPtr element(elements->item(_variant_t(index), _variant_t()));
				MSHTML::IHTMLElementCollectionPtr children(element ? MSHTML::IHTMLElementCollectionPtr(element->children) : MSHTML::IHTMLElementCollectionPtr());
				if (element && (!className || U::scmp(element->className, className) == 0) && (!children || children->length == 0) && CString((const wchar_t*)element->innerHTML).Trim().IsEmpty()) ++count;
			}
			return count;
		};
		const long beforeEmptyDivs = countEmpty(L"DIV"), beforeEmptyParagraphs = countEmpty(L"P"), beforeEmptyStanzas = countEmpty(L"DIV", L"stanza");
		const CString before((const wchar_t*)body->innerHTML);
		const bool endInPoem = wcscmp(selectionMode, L"end-in-poem") == 0 || wcscmp(selectionMode, L"poem-only") == 0;
		MSHTML::IHTMLElementPtr originalPoem, originalOutside;
		if (endInPoem) {
			originalPoem = last->parentElement;
			while (originalPoem && U::scmp(originalPoem->className, L"poem")) originalPoem = originalPoem->parentElement;
			originalOutside = wcscmp(selectionMode, L"poem-only") == 0
				? MSHTML::IHTMLElementPtr(MSHTML::IHTMLDOMNodePtr(originalPoem)->nextSibling)
				: MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(paragraphs->length - 1), _variant_t()));
		}
		const CString poemBefore(originalPoem ? (const wchar_t*)originalPoem->outerHTML : L"");
		const CString outsideBefore(originalOutside ? (const wchar_t*)originalOutside->outerHTML : L"");
		const long beforeParagraphs = paragraphs->length;
		const bool dirtyBefore = m_doc->DocChanged();
		FbeStructure::StructuralTrace trace(traceLength ? tracePath : nullptr,
			cite ? L"cite" : L"poem", traceCaseLength ? traceCase : L"runtime");
		FbeStructure::BodyStructuralEditor extracted(m_doc->m_body.Document(), m_doc->m_body.MarkupServices(), trace.IsEnabled() ? &trace : nullptr);
		const FbeStructure::CitePoemFailurePoint failurePoint = citePoemFaultLength
			? (wcscmp(citePoemFault, L"after-insert") == 0 ? FbeStructure::CitePoemFailurePoint::AfterInsert
				: wcscmp(citePoemFault, L"before-selection") == 0 ? FbeStructure::CitePoemFailurePoint::BeforeSelection
				: FbeStructure::CitePoemFailurePoint::BeforeMutation)
			: FbeStructure::CitePoemFailurePoint::None;
		bool unsupportedWarningObserved = false;
		auto apply = [&](bool checkOnly) -> FbeStructure::StructuralOperationResult {
			// The command route deliberately goes through CMainFrame.  The check
			// remains a direct production preflight; WM_COMMAND itself only has the
			// historical bool result boundary and does not expose the rich result.
			if (viaCommand && !checkOnly) {
				const CString commandBefore((const wchar_t*)body->innerHTML);
				m_doc->m_body.SetFocus();
				::SetFocus(m_doc->m_body);
				const bool inspectWarning = wcscmp(traceCase, L"cite-incomplete-message") == 0;
				std::atomic<bool> done(false), observed(false);
				std::thread closer;
				if (inspectWarning) closer = std::thread([&]() {
					const ULONGLONG deadline = ::GetTickCount64() + 5000;
					while (!done.load() && ::GetTickCount64() < deadline) {
						::EnumWindows([](HWND window, LPARAM arg) -> BOOL {
							DWORD pid = 0; ::GetWindowThreadProcessId(window, &pid);
							if (pid != ::GetCurrentProcessId() || !::IsWindowVisible(window)) return TRUE;
							wchar_t type[80] = {}; ::GetClassNameW(window, type, _countof(type));
							if (wcscmp(type, L"#32770") && wcscmp(type, L"FBEThemedMessageDialog")) return TRUE;
							HWND button = ::GetDlgItem(window, IDOK);
							if (!button) button = ::GetDlgItem(window, IDCANCEL);
							if (!button) return TRUE;
							wchar_t title[128] = {}; ::GetWindowTextW(window, title, _countof(title));
							if (wcscmp(title, L"FictionBook Editor")) return TRUE;
							reinterpret_cast<std::atomic<bool>*>(arg)->store(true);
							::PostMessageW(button, BM_CLICK, 0, 0); return FALSE;
						}, reinterpret_cast<LPARAM>(&observed));
						if (observed.load()) break;
						::Sleep(10);
					}
				});
				SendMessage(WM_COMMAND, MAKEWPARAM(cite ? ID_EDIT_INS_CITE : ID_EDIT_INS_POEM, 0), 0);
				done.store(true); if (closer.joinable()) closer.join();
				unsupportedWarningObserved = observed.load();
				return commandBefore != CString((const wchar_t*)body->innerHTML)
					? FbeStructure::StructuralOperationResult::Applied()
					: FbeStructure::StructuralOperationResult::NotApplicable();
			}
			if (viaWrapper)
				return cite ? m_doc->m_body.InsertCiteResult(checkOnly, failurePoint) : m_doc->m_body.InsertPoemResult(checkOnly, failurePoint);
			return cite ? extracted.InsertCite(checkOnly, failurePoint) : extracted.InsertPoem(checkOnly, failurePoint);
		};
		const FbeStructure::StructuralOperationResult checkResult = apply(true);
		const bool warningCommandEnabled = wcscmp(traceCase, L"cite-incomplete-message") != 0 || m_doc->m_body.InsertCite(true);
		MSHTML::IHTMLTxtRangePtr selectionAfterCheck(m_doc->m_body.Document()->selection->createRange());
		const bool checkDomUnchanged = before == CString((const wchar_t*)body->innerHTML);
		const bool checkSelectionUnchanged = selectionAfterCheck &&
			range->compareEndPoints(L"StartToStart", selectionAfterCheck) == 0 &&
			range->compareEndPoints(L"EndToEnd", selectionAfterCheck) == 0;
		const bool checkDirtyUnchanged = dirtyBefore == m_doc->DocChanged();
		const FbeStructure::StructuralOperationResult applyResult = apply(false);
		const bool checkAllowed = checkResult.IsApplied();
		const bool applied = applyResult.IsApplied();
		const CString after((const wchar_t*)body->innerHTML);
		bool preservedPoemAndOutside = !endInPoem;
		if (endInPoem) {
			MSHTML::IHTMLElementPtr foundCite, foundPoem;
			MSHTML::IHTMLElementCollectionPtr blocks(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV"));
			for (long i = 0; blocks && i < blocks->length; ++i) {
				MSHTML::IHTMLElementPtr block(blocks->item(_variant_t(i), _variant_t()));
				if (!U::scmp(block->className, L"cite")) foundCite = block;
				if (!U::scmp(block->className, L"poem")) foundPoem = block;
			}
			MSHTML::IHTMLDOMNodePtr next(foundCite ? MSHTML::IHTMLDOMNodePtr(foundCite)->nextSibling : nullptr);
			MSHTML::IHTMLElementPtr nextElement(next);
			preservedPoemAndOutside = foundCite && foundPoem && foundPoem->parentElement == foundCite &&
				poemBefore == CString((const wchar_t*)foundPoem->outerHTML) && nextElement &&
				outsideBefore == CString((const wchar_t*)nextElement->outerHTML);
		}
		if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_STRUCTURE_SAVE_APPLIED", nullptr, 0)) {
			int line = 0, column = 0;
			const bool validated = applied && preservedPoemAndOutside && m_doc->Validate(line, column);
			const bool savedApplied = validated && m_doc->Save();
			const char* result = savedApplied ? "post-save=pass\r\n" : "post-save=fail\r\n";
			output.Write(result, static_cast<DWORD>(strlen(result)), &written);
			output.Flush(); output.Close(); ::PostQuitMessage(savedApplied ? 0 : 1); return 0;
		}
		if (citePoemFaultLength) {
			MSHTML::IHTMLTxtRangePtr selectionAfterApply(m_doc->m_body.Document()->selection->createRange());
			const bool selectionUnchanged = selectionAfterApply &&
				range->compareEndPoints(L"StartToStart", selectionAfterApply) == 0 &&
				range->compareEndPoints(L"EndToEnd", selectionAfterApply) == 0;
			const bool observedChanged = before != after;
			const bool dirtyChanged = dirtyBefore != m_doc->DocChanged();
			BOOL handled = FALSE;
			if (observedChanged) m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			const bool expectedChanged = wcscmp(citePoemFault, L"before-mutation") != 0;
			const bool restored = before == CString((const wchar_t*)body->innerHTML);
			bool recovery = false;
			if (restored) {
				MSHTML::IHTMLElementPtr recoveryContainer;
				MSHTML::IHTMLElementCollectionPtr recoveryDivs(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV"));
				for (long index = 0; recoveryDivs && index < recoveryDivs->length; ++index) {
					MSHTML::IHTMLElementPtr div(recoveryDivs->item(_variant_t(index), _variant_t()));
					if (div && U::scmp(div->className, targetClass) == 0) { recoveryContainer = div; break; }
				}
				MSHTML::IHTMLElementCollectionPtr recoveryParagraphs(recoveryContainer ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(recoveryContainer)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
				MSHTML::IHTMLElementPtr recoveryFirst(recoveryParagraphs && recoveryParagraphs->length ? MSHTML::IHTMLElementPtr(recoveryParagraphs->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr());
				MSHTML::IHTMLTxtRangePtr recoveryRange(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
				if (recoveryFirst && recoveryRange) {
					recoveryRange->moveToElementText(recoveryFirst); recoveryRange->collapse(VARIANT_TRUE);
					if (!CString((const wchar_t*)recoveryFirst->innerText).IsEmpty()) recoveryRange->move(L"character", 1);
					recoveryRange->select();
					const FbeStructure::StructuralOperationResult recoveryResult = cite
						? m_doc->m_body.InsertCiteResult(false) : m_doc->m_body.InsertPoemResult(false);
					const CString recoveryAfter((const wchar_t*)body->innerHTML);
					BOOL recoveryHandled = FALSE;
					m_doc->m_body.OnUndo(0, 0, m_doc->m_body, recoveryHandled);
					const bool recoveryUndo = before == CString((const wchar_t*)body->innerHTML);
					m_doc->m_body.OnRedo(0, 0, m_doc->m_body, recoveryHandled);
					const bool recoveryRedo = recoveryAfter == CString((const wchar_t*)body->innerHTML);
					m_doc->m_body.OnUndo(0, 0, m_doc->m_body, recoveryHandled);
					recovery = recoveryResult.IsApplied() && recoveryAfter != before && recoveryUndo && recoveryRedo && before == CString((const wchar_t*)body->innerHTML);
				}
			}
			const bool passed = checkResult.IsApplied() && checkDomUnchanged && checkSelectionUnchanged && checkDirtyUnchanged &&
				applyResult.HasTechnicalFailure() && applyResult.error == E_FAIL && observedChanged == expectedChanged &&
				applyResult.documentChanged == observedChanged && recovery && (expectedChanged ? restored : selectionUnchanged && !dirtyChanged && restored);
			CStringA row;
			row.Format("%s\t%s\t%s\t%d\t%s\t%s\t%s\t%ld\t%ld\t%d\t%d\t1\t1\t%ld\t0\t0\t0\t-\t0\t0\t0\t0\t0\t%d\t0\t%s\t%s\t%s\t0x%08lX\t%d\r\n", cite ? "cite" : poem ? "poem" : "unknown", (LPCSTR)targetName, (LPCSTR)selectionName, selectionCollapsed, (LPCSTR)selectionTextSummary, (LPCSTR)selectionHtmlSummary, (LPCSTR)selectionParentSummary, selectionStartToFirstStart, selectionEndToFirstEnd, checkAllowed, restored, beforeParagraphs, recovery ? 1 : 0, passed ? "pass" : "fail", checkResult.IsApplied() ? "applied" : checkResult.HasTechnicalFailure() ? "failed" : "not-applicable", applyResult.IsApplied() ? "applied" : applyResult.HasTechnicalFailure() ? "failed" : "not-applicable", static_cast<unsigned long>(applyResult.error), applyResult.documentChanged ? 1 : 0);
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush(); output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
		}
		if (!applied || before == after) {
			MSHTML::IHTMLTxtRangePtr selectionAfterApply(m_doc->m_body.Document()->selection->createRange());
			const bool applySelectionUnchanged = selectionAfterApply &&
				range->compareEndPoints(L"StartToStart", selectionAfterApply) == 0 &&
				range->compareEndPoints(L"EndToEnd", selectionAfterApply) == 0;
			const bool applyDomUnchanged = before == after;
			const bool applyDirtyUnchanged = dirtyBefore == m_doc->DocChanged();
			const bool genuineNotApplicable = (applyResult.status == FbeStructure::StructuralOperationStatus::NotApplicable ||
				applyResult.status == FbeStructure::StructuralOperationStatus::UnsupportedRange) &&
				checkDomUnchanged && checkSelectionUnchanged && checkDirtyUnchanged &&
				applyDomUnchanged && applySelectionUnchanged && applyDirtyUnchanged &&
				(wcscmp(traceCase, L"cite-incomplete-message") != 0 || (unsupportedWarningObserved && warningCommandEnabled));
			const char* reason = genuineNotApplicable ? "not-applicable" : "operation-failed";
			CStringA row;
			row.Format("%s\t%s\t%s\t%d\t%s\t%s\t%s\t%ld\t%ld\t%d\t0\t0\t0\t%ld\t0\t0\t0\t-\t0\t0\t0\t0\t0\t0\t0\t%s\t%s\t%s\t0x%08lX\t%d\r\n", cite ? "cite" : "poem", (LPCSTR)targetName, (LPCSTR)selectionName, selectionCollapsed, (LPCSTR)selectionTextSummary, (LPCSTR)selectionHtmlSummary, (LPCSTR)selectionParentSummary, selectionStartToFirstStart, selectionEndToFirstEnd, checkAllowed, beforeParagraphs, reason, checkResult.IsApplied() ? "applied" : checkResult.HasTechnicalFailure() ? "failed" : "not-applicable", applyResult.IsApplied() ? "applied" : applyResult.HasTechnicalFailure() ? "failed" : "not-applicable", static_cast<unsigned long>(applyResult.error), applyResult.documentChanged ? 1 : 0);
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); ::PostQuitMessage(1); return 0;
		}
		BOOL handled = FALSE;
		auto invokeEditorCommand = [&](WORD commandId)
		{
			if (viaCommand) {
				// Exercise the same CMainFrame routing used by the Edit menu and
				// shortcuts.  Other scenarios intentionally retain the direct view
				// calls to isolate structural-editor Undo units.
				m_doc->m_body.SetFocus();
				::SetFocus(m_doc->m_body);
				SendMessage(WM_COMMAND, MAKEWPARAM(commandId, 0), 0);
			}
			else if (commandId == ID_EDIT_UNDO)
				m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			else
				m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled);
		};
		invokeEditorCommand(ID_EDIT_UNDO);
		const CString undo((const wchar_t*)body->innerHTML);
		invokeEditorCommand(ID_EDIT_REDO);
		const CString redo((const wchar_t*)body->innerHTML);
		auto countClass = [&](const wchar_t* className) -> long
		{
			long count = 0;
			MSHTML::IHTMLElementCollectionPtr divs(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV"));
			for (long index = 0; divs && index < divs->length; ++index) {
				MSHTML::IHTMLElementPtr div(divs->item(_variant_t(index), _variant_t()));
				if (div && U::scmp(div->className, className) == 0) ++count;
			}
			return count;
		};
		const long citeCount = countClass(L"cite"), poemCount = countClass(L"poem"), stanzaCount = countClass(L"stanza");
		CString poemText;
		MSHTML::IHTMLElementCollectionPtr poemElements(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV"));
		for (long index = 0; poemElements && index < poemElements->length; ++index) {
			MSHTML::IHTMLElementPtr poemElement(poemElements->item(_variant_t(index), _variant_t()));
			if (poemElement && U::scmp(poemElement->className, L"poem") == 0) { poemText = (const wchar_t*)poemElement->innerText; break; }
		}
		const CStringA poemTextSummary(utf16Summary(poemText));
		const long emptyDivsAfterRedo = countEmpty(L"DIV"), emptyParagraphsAfterRedo = countEmpty(L"P"), emptyStanzasAfterRedo = countEmpty(L"DIV", L"stanza");
		invokeEditorCommand(ID_EDIT_UNDO);
		const CString restored((const wchar_t*)body->innerHTML);
		const long undoEmptyDivs = countEmpty(L"DIV"), undoEmptyParagraphs = countEmpty(L"P"), undoEmptyStanzas = countEmpty(L"DIV", L"stanza");
		const long emptyDivs = (emptyDivsAfterRedo > undoEmptyDivs ? emptyDivsAfterRedo : undoEmptyDivs) - beforeEmptyDivs;
		const long emptyParagraphs = (emptyParagraphsAfterRedo > undoEmptyParagraphs ? emptyParagraphsAfterRedo : undoEmptyParagraphs) - beforeEmptyParagraphs;
		const long emptyStanzas = (emptyStanzasAfterRedo > undoEmptyStanzas ? emptyStanzasAfterRedo : undoEmptyStanzas) - beforeEmptyStanzas;
		const bool undone = before == undo && before == restored;
		const bool redone = after == redo;
		bool sequential = true;
		if (repeat) {
			range->select();
			const bool secondApplied = apply(false).IsApplied();
			const CString secondAfter((const wchar_t*)body->innerHTML);
			invokeEditorCommand(ID_EDIT_UNDO);
			const CString secondUndo((const wchar_t*)body->innerHTML);
			invokeEditorCommand(ID_EDIT_REDO);
			const CString secondRedo((const wchar_t*)body->innerHTML);
			invokeEditorCommand(ID_EDIT_UNDO);
			const CString secondRestored((const wchar_t*)body->innerHTML);
			sequential = secondApplied && before == secondUndo && secondAfter == secondRedo && before == secondRestored;
		}
		bool structure = cite ? citeCount == 1 && poemCount == (endInPoem ? 1 : 0) : poemCount == 1 && stanzaCount >= 1;
		structure = structure && preservedPoemAndOutside;
		// MSHTML Save resets its undo/redo history.  Check the one-step Redo before
		// saving, then persist the independently restored Undo state below.
		int validationLine = 0, validationColumn = 0;
		const bool undoValidated = before == restored && m_doc->Validate(validationLine, validationColumn);
		const bool undoSaved = undoValidated && m_doc->Save();
		const bool saved = undoSaved;
		const bool passed = undone && redone && sequential && structure && emptyDivs == 0 && emptyParagraphs == 0 && emptyStanzas == 0 && undoValidated && undoSaved;
		CStringA row;
		row.Format("%s\t%s\t%s\t%d\t%s\t%s\t%s\t%ld\t%ld\t%d\t%d\t%d\t%d\t%ld\t%ld\t%ld\t%ld\t%s\t%ld\t%ld\t%ld\t%d\t%d\t0\t%d\t%s\t%s\t%s\t0x%08lX\t%d\r\n", cite ? "cite" : "poem", (LPCSTR)targetName, (LPCSTR)selectionName, selectionCollapsed, (LPCSTR)selectionTextSummary, (LPCSTR)selectionHtmlSummary, (LPCSTR)selectionParentSummary, selectionStartToFirstStart, selectionEndToFirstEnd, checkAllowed, undone, redone, sequential,
			beforeParagraphs, citeCount, poemCount, stanzaCount, (LPCSTR)poemTextSummary, emptyDivs, emptyParagraphs, emptyStanzas, undoValidated, undoSaved, saved, passed ? "pass" : "fail", checkResult.IsApplied() ? "applied" : checkResult.HasTechnicalFailure() ? "failed" : "not-applicable", applyResult.IsApplied() ? "applied" : applyResult.HasTechnicalFailure() ? "failed" : "not-applicable", static_cast<unsigned long>(applyResult.error), applyResult.documentChanged ? 1 : 0);
		output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush(); output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
	}
