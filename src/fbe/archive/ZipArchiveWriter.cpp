#include "stdafx.h"
#include "ArchiveReader.h"

#define LIBARCHIVE_STATIC
#include <archive.h>
#include <archive_entry.h>
#include <string>

namespace
{
class Reader { public: Reader() : value(archive_read_new()) {} ~Reader() { if(value) archive_read_free(value); } archive* value; };
class Writer { public: Writer() : value(archive_write_new()) {} ~Writer() { if(value) archive_write_free(value); } archive* value; };

bool OpenZipReader(archive* reader, const CString& path)
{
	return reader && archive_read_support_filter_none(reader) == ARCHIVE_OK &&
		archive_read_support_format_zip(reader) == ARCHIVE_OK &&
		archive_read_open_filename_w(reader, path, 10240) == ARCHIVE_OK;
}

bool OpenZipWriter(archive* writer, const CString& path)
{
	return writer && archive_write_set_format_zip(writer) == ARCHIVE_OK &&
		archive_write_set_options(writer, "hdrcharset=UTF-8") == ARCHIVE_OK &&
		archive_write_open_filename_w(writer, path) == ARCHIVE_OK;
}

CString PathOf(archive_entry* entry)
{
	const wchar_t* wide = archive_entry_pathname_w(entry);
	return wide ? CString(wide) : CString();
}

bool WriteBytes(archive* writer, const unsigned char* bytes, size_t size)
{
	while (size)
	{
		const la_ssize_t written = archive_write_data(writer, bytes, size);
		if (written <= 0 || static_cast<size_t>(written) > size) return false;
		bytes += written;
		size -= static_cast<size_t>(written);
	}
	return true;
}

bool CopyPayload(archive* reader, archive* writer)
{
	unsigned char buffer[64 * 1024];
	for (;;)
	{
		const la_ssize_t read = archive_read_data(reader, buffer, sizeof(buffer));
		if (read == 0) return true;
		if (read < 0) return false;
		if (!WriteBytes(writer, buffer, static_cast<size_t>(read))) return false;
	}
}

std::string Utf8Path(const CString& path)
{
	const int length = ::WideCharToMultiByte(CP_UTF8, 0, path, -1, NULL, 0, NULL, NULL);
	if (length <= 1) return std::string();
	std::vector<char> buffer(static_cast<size_t>(length));
	if (::WideCharToMultiByte(CP_UTF8, 0, path, -1, &buffer[0], length, NULL, NULL) != length) return std::string();
	return std::string(&buffer[0]);
}

}

namespace FbeArchive
{
bool WriteZipDocument(const CString& destination, const Entry& entry, IStream* payload, Error& error,
	const std::function<bool()>& cancel)
{
	error = Error();
	if (entry.uncompressedSize > kMaximumDocumentBytes) { error.code = ErrorCode::EntryTooLarge; return false; }
	error.code = ErrorCode::WriteFailed;
	if (!payload || DetectFictionBookFileType(entry.path) != FictionBookFileType::Fb2 ||
		entry.path.FindOneOf(L"<>:\"/\\|?*") >= 0) return false;
	for (int index = 0; index < entry.path.GetLength(); ++index)
		if (entry.path[index] < L' ') return false;
	const auto name = Utf8Path(entry.path);
	if (name.empty()) return false;
	if (cancel && cancel()) { error.code = ErrorCode::Cancelled; return false; }
	Writer writer;
	if (!OpenZipWriter(writer.value, destination)) return false;
	archive_entry* header = archive_entry_new();
	if (!header) return false;
	archive_entry_set_pathname_utf8(header, name.c_str());
	archive_entry_set_filetype(header, AE_IFREG);
	archive_entry_set_perm(header, 0644);
	archive_entry_set_size(header, static_cast<la_int64_t>(entry.uncompressedSize));
	const int headerResult = archive_write_header(writer.value, header);
	archive_entry_free(header);
	if (headerResult != ARCHIVE_OK) return false;
	unsigned char buffer[64 * 1024];
	for (auto remaining = entry.uncompressedSize; remaining;) {
		if (cancel && cancel()) { error.code = ErrorCode::Cancelled; return false; }
		const auto request = static_cast<ULONG>((std::min)(remaining, static_cast<unsigned __int64>(sizeof(buffer))));
		ULONG read = 0;
		if (FAILED(payload->Read(buffer, request, &read)) || !read || read > request ||
			!WriteBytes(writer.value, buffer, read)) return false;
		remaining -= read;
	}
	if (archive_write_finish_entry(writer.value) != ARCHIVE_OK || archive_write_close(writer.value) != ARCHIVE_OK)
		return false;
	error = Error();
	return true;
}

bool RewriteZipEntry(const CString& storagePath, const Entry& target,
	const std::vector<unsigned char>& replacement, Error& error)
{
	error = Error();
	if (replacement.size() > kMaximumDocumentBytes) { error.code = ErrorCode::EntryTooLarge; return false; }
	CString directory(storagePath); const int slash = directory.ReverseFind(L'\\');
	if (slash < 0) directory = L"."; else directory = directory.Left(slash);
	wchar_t temporaryPath[MAX_PATH] = {};
	if (::GetTempFileNameW(directory, L"fza", 0, temporaryPath) == 0) { error.code = ErrorCode::WriteFailed; error.systemError = ::GetLastError(); return false; }
	const CString temporary(temporaryPath);
	// GetTempFileName creates the placeholder.  libarchive opens a new output
	// archive, so remove that placeholder before handing the path to it.
	if (!::DeleteFileW(temporary)) { error.code = ErrorCode::WriteFailed; error.systemError = ::GetLastError(); return false; }
	bool completed = false;
	Reader reader; Writer writer;
	if (!OpenZipReader(reader.value, storagePath) || !OpenZipWriter(writer.value, temporary))
	{
		error.code = ErrorCode::WriteFailed;
		if (writer.value) error.systemError = static_cast<DWORD>(archive_errno(writer.value));
		goto cleanup;
	}
	archive_entry* header = NULL; unsigned int ordinal = 0; bool replaced = false;
	for (;;)
	{
		const int next = archive_read_next_header(reader.value, &header);
		if (next == ARCHIVE_EOF) break;
		if (next != ARCHIVE_OK && next != ARCHIVE_WARN) { error.code = ErrorCode::Corrupted; goto cleanup; }
		archive_entry* copy = archive_entry_clone(header);
		if (copy == NULL) { error.code = ErrorCode::WriteFailed; goto cleanup; }
		// Keep all cloned metadata, but normalize the name into the ZIP writer's
		// UTF-8 header path so Unicode entries remain writable.
		const CString entryPath = PathOf(header);
		const std::string utf8Path = Utf8Path(entryPath);
		if (utf8Path.empty()) { archive_entry_free(copy); error.code = ErrorCode::WriteFailed; goto cleanup; }
		archive_entry_set_pathname_utf8(copy, utf8Path.c_str());
		const bool match = ordinal == target.occurrence && archive_entry_filetype(header) == AE_IFREG && PathOf(header) == target.path;
		if (match) archive_entry_set_size(copy, static_cast<la_int64_t>(replacement.size()));
		const int writeHeader = archive_write_header(writer.value, copy);
		archive_entry_free(copy);
		if (writeHeader < ARCHIVE_WARN) { error.code = ErrorCode::WriteFailed; goto cleanup; }
		if (match)
		{
			if (!WriteBytes(writer.value, replacement.data(), replacement.size())) { error.code = ErrorCode::WriteFailed; goto cleanup; }
			if (archive_write_finish_entry(writer.value) < ARCHIVE_WARN) { error.code = ErrorCode::WriteFailed; goto cleanup; }
			archive_read_data_skip(reader.value); replaced = true;
		}
		else if (!CopyPayload(reader.value, writer.value) || archive_write_finish_entry(writer.value) < ARCHIVE_WARN) { error.code = ErrorCode::WriteFailed; goto cleanup; }
		++ordinal;
	}
	if (!replaced) { error.code = ErrorCode::EntryNotFound; goto cleanup; }
	if (archive_write_close(writer.value) < ARCHIVE_WARN) { error.code = ErrorCode::WriteFailed; goto cleanup; }
	// archive_*_close completes the stream but libarchive keeps its Win32
	// callback object until free.  Release both objects before replacing the
	// original: otherwise the reader/writer can retain a sharing handle and
	// ReplaceFileW fails with ERROR_SHARING_VIOLATION.
	archive_write_free(writer.value); writer.value = NULL;
	// ReplaceFile cannot atomically replace an archive while our reader still
	// owns its source handle on Windows.
	if (archive_read_close(reader.value) != ARCHIVE_OK) { error.code = ErrorCode::Corrupted; goto cleanup; }
	archive_read_free(reader.value); reader.value = NULL;
	// Antivirus and Explorer can briefly retain a newly-created test/archive
	// file.  Retry only transient sharing failures; the original remains intact
	// until ReplaceFileW succeeds.
	for (int attempt = 0;; ++attempt)
	{
		if (::ReplaceFileW(storagePath, temporary, NULL, REPLACEFILE_WRITE_THROUGH, NULL, NULL)) break;
		error.systemError = ::GetLastError();
		if ((error.systemError != ERROR_SHARING_VIOLATION && error.systemError != ERROR_ACCESS_DENIED &&
			error.systemError != ERROR_UNABLE_TO_REMOVE_REPLACED) || attempt == 29)
		{
			error.code = ErrorCode::ReplaceFailed; goto cleanup;
		}
		::Sleep(100);
	}
	completed = true;
cleanup:
	if (!completed) ::DeleteFileW(temporary);
	return completed;
}
}
