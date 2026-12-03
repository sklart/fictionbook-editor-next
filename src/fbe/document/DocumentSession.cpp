#include "stdafx.h"
#include "DocumentSession.h"

const DocumentLocation& DocumentSession::Location() const { return m_state.Location(); }
bool DocumentSession::IsArchive() const { return m_state.Location().IsArchive(); }
bool DocumentSession::HasDocument() const { return m_state.HasDocument(); }
void DocumentSession::CloseDocument() { m_state.CloseDocument(); }
void DocumentSession::NewDocument() { m_state.NewDocument(); ++m_openGeneration; }
void DocumentSession::OpenNormal(const CString& path, FictionBookFileType documentType) { m_state.OpenNormal(path, documentType); ++m_openGeneration; }
void DocumentSession::OpenArchive(const DocumentLocation& location) { m_state.OpenArchive(location); ++m_openGeneration; }
void DocumentSession::SaveAsNormal(const CString& path, FictionBookFileType documentType) { m_state.SaveAsNormal(path, documentType); }
void DocumentSession::Saved() { m_state.Saved(); }
void DocumentSession::SavedArchive(const DocumentLocation& location) { m_state.OpenArchive(location); }
void DocumentSession::ReloadedNormal(const CString& path, FictionBookFileType documentType) { m_state.ReloadedNormal(path, documentType); ++m_openGeneration; }
void DocumentSession::RestoreArchive(const DocumentLocation& location) { m_state.RestoreArchive(location); }
void DocumentSession::AcceptExternalVersion() { m_state.AcceptExternalVersion(); }
