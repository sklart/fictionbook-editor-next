        if (request->scriptingMethod >= 164 && request->scriptingMethod <= 168) {
            bool awaitingSourceSavePoint = false;
            const auto markWrittenSource = [&]() {
                if (!awaitingSourceSavePoint || !request->fileCommitted) return;
                m_source.SendMessage(SCI_SETSAVEPOINT);
                m_source_view_session.FinishSaveSynchronization();
                awaitingSourceSavePoint = false;
            };
            try {
                FbeScripts::DocumentSave::CheckContext(m_doc);
                if (!m_doc->BeginUserSave()) CheckError(E_UNEXPECTED);
                struct DocSaveScope { FB::Doc* doc; ~DocSaveScope() { doc->EndUserSave(); } } docSaveScope{m_doc};
                static thread_local bool saving = false;
                if (saving) CheckError(E_UNEXPECTED);
                struct Guard {bool& flag;Guard(bool& value):flag(value){flag=true;}~Guard(){flag=false;}} guard(saving);
                const DISPID method = request->scriptingMethod;
                bool current = method == 164;
                FbeScripts::DocumentSave::Options options;
                CString path;
                if (method != 164 && method != 167) {
                    path = FbeScripts::DocumentSave::Path(request->arguments[0].bstrVal);
                    const bool same = FbeScripts::DocumentSave::SameFile(path, m_document_session.Location().storagePath) ||
                        FbeScripts::DocumentSave::SameFile(path, m_doc->m_filename);
                    if (method == 165) current = same;
                    else if (same) CheckError(E_ACCESSDENIED);
                    if (method == 168) options = FbeScripts::DocumentSave::Parse(request->arguments[1].bstrVal);
                    else options.overwrite = request->arguments[1].boolVal != VARIANT_FALSE;
                    if (method == 165 && current && !options.overwrite) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS));
                    if (method == 165 && !current) options.format = DetectFictionBookFileType(path) == FictionBookFileType::Fbd ? L"fbd" : L"fb2";
                }
                const bool modifiedSource = IsSourceActive() && m_source.SendMessage(SCI_GETMODIFY);
                const bool synchronizeSource = modifiedSource && current && request->commitModifiedSourceOnSave;
                if (method <= 165) {
                    // The public standalone save calls still require Source to be applied.
                    if (modifiedSource && (!synchronizeSource || m_bad_xml))
                        CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
                    if (current) {
                        const auto& location = m_document_session.Location();
                        if (!m_doc->m_namevalid || location.storagePath.IsEmpty()) CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
                        if (location.containerKind == DocumentContainerKind::Rar) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
                        if (IsDocumentLocationModified(location)) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_INVALID));
                    }
                }
                const FictionBookFileType target = options.format == L"current" ? m_doc->GetDocumentFileType() :
                    (options.format == L"fb2" ? FictionBookFileType::Fb2 : FictionBookFileType::Fbd);
                if (!current && method != 167 && DetectFictionBookFileType(path) != target) CheckError(E_INVALIDARG);
                CString encoding = options.encoding == L"utf-8" ? L"utf-8" :
                    (m_doc->HasScriptSaveEncoding() ? m_doc->EffectiveSaveEncoding() : m_doc->m_encoding);
                CString message;
                FB::Doc::RecoveryBinarySnapshot binaryBefore;
                const bool protectBinaries = !IsSourceActive() && (method == 164 || method == 165);
                if (protectBinaries && !m_doc->CaptureRecoveryBinaries(binaryBefore)) CheckError(E_FAIL);
                MSXML2::IXMLDOMDocument2Ptr snapshot;
                SourceDocumentText source;
                if (IsSourceActive()) {
					if (SourceDocumentTransfer::ReadSourceText(m_source, source, SourceTextFormat::TextWithUtf8) != SourceTransitionResult::Success) CheckError(E_FAIL);
                    if (std::find(source.utf8.begin(), source.utf8.end()-1, '\0') != source.utf8.end()-1) CheckError(E_INVALIDARG);
                    if (!source.utf8.empty() && !::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, source.utf8.data(),
                        static_cast<int>(source.utf8.size()-1), NULL, 0)) CheckError(E_INVALIDARG);
                    if (options.encoding == L"current") {
                        const CString declared = SourceDocumentTransfer::ExtractXmlDeclarationEncoding(source.text);
                        if (!declared.IsEmpty()) encoding = declared;
                    }
                    snapshot = FB::Doc::CreateDetachedScriptingXml();
                    if (snapshot->loadXML(_bstr_t(source.text)) != VARIANT_TRUE) CheckError(E_INVALIDARG);
                } else snapshot = m_doc->CreateScriptingSnapshot(encoding, message);
                if (!snapshot) CheckError(E_FAIL);
                // Only detached XML is changed, including an explicit declaration.
                FbeScripts::DocumentSave::SetSnapshotEncoding(snapshot, encoding);
                if (IsSourceActive()) {
                    if (!SourceDocumentTransfer::IsSupportedXmlEncoding(encoding)) CheckError(E_INVALIDARG);
                    // loadXML accepts Unicode text independently of its declared
                    // byte encoding. Ask the same MSXML writer used for copies
                    // to validate that encoding, also for the BSTR-only API.
                    auto probe = U::CreateDocument(false);
                    if (probe->loadXML(_bstr_t(L"<?xml version=\"1.0\" encoding=\"" + encoding + L"\"?><probe/>")) != VARIANT_TRUE) CheckError(E_INVALIDARG);
                    FbeScripts::DocumentSave::Bytes(probe);
                }
                const _bstr_t xml = snapshot->xml;
                bool valid = false;int line = 0, column = 0;
                CheckError(m_doc->ValidateForScripting(xml, valid, line, column, message, target));
                if (!valid) CheckError(E_INVALIDARG);
                FbeScripts::DocumentSave::ValidateBinaries(snapshot);
                if (method == 167) {
                    if (xml.length() > 4U * 1024 * 1024) CheckError(HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW));
                    request->returnValue = static_cast<LPCWSTR>(xml);
                } else {
                    const auto bytes = FbeScripts::DocumentSave::Bytes(snapshot, synchronizeSource || m_doc->HasScriptSaveEncoding());
                    DocumentSaveController controller;
                    if (current) {
                        if (synchronizeSource) {
                            m_source_view_session.BeginSaveSynchronization();
                            if (CommitSourceDocument() != EditorSourceOperationResult::Success)
                                CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
                            const auto length = m_source.SendMessage(SCI_GETLENGTH);
                            const auto* currentText = reinterpret_cast<const char*>(m_source.SendMessage(SCI_GETCHARACTERPOINTER));
                            if (!currentText || static_cast<size_t>(length) != source.utf8.size() - 1 ||
                                memcmp(currentText, source.utf8.data(), static_cast<size_t>(length)) != 0)
                                CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
                            awaitingSourceSavePoint = true;
                        }
                        const auto saved = controller.SaveCurrentSnapshot(m_document_session, bytes, request->fileCommitted);
                        if (!saved.Succeeded()) CheckError(saved.archiveError.systemError ? HRESULT_FROM_WIN32(saved.archiveError.systemError) : E_FAIL);
                        markWrittenSource();
                        if (synchronizeSource && AutomationSaveFault(L"after-write")) CheckError(E_FAIL);
                        if (protectBinaries) m_doc->ProtectSavedBinaries(binaryBefore);
                        CommitSuccessfulSave();
                        if (protectBinaries) m_doc->ArmScriptDescriptionCheck();
                    } else if (method == 165) {
                        controller.SaveAsSnapshot(m_document_session, path, target, bytes, options.overwrite);
                        const bool changedType = m_doc->GetDocumentFileType() != target;
                        m_doc->m_filename = path;m_doc->m_namevalid = true;m_doc->SetDocumentFileType(target);
                        m_recentDocuments.OnSavedAsNormal(path);
                        if (changedType) ResetValidationStatus();
                        if (protectBinaries) m_doc->ProtectSavedBinaries(binaryBefore);
                        CommitSuccessfulSave();
                        if (protectBinaries) m_doc->ArmScriptDescriptionCheck();
                        if (!request->classicCompatibility) U::SetCurrentDirectoryToFile(path);
                    } else DocumentSaveController::WriteSnapshot(bytes, path, options.overwrite);
                    if (method <= 165) {
                        m_need_title_update = true;InvalidateUi(UiDirtyDocument | UiDirtyStatus | UiDirtyToolbar);
                        UpdateStatusBar();
                    }
                    request->returnValue = true;
                }
                request->succeeded = true;
            } catch (const _com_error& error) {request->error = error.Error();}
            catch (const std::bad_alloc&) {request->error = E_OUTOFMEMORY;}
            catch (const CAtlException& error) {request->error = error.m_hr;}
            if (request->fileCommitted && FAILED(request->error)) {
                markWrittenSource();
                request->error = FbeScripts::SavedWithPendingState;
            }
            return 1;
        }
