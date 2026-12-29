#pragma once

namespace FB::NewDocumentMetadata
{
	enum class ImportResult { Ok, Unreadable, TooLarge, Invalid, UnsupportedHistory };

	// Produces a path-free snapshot suitable for the ordinary Settings.xml transaction.
	// On failure the caller's previous snapshot remains untouched.
	ImportResult Import(const CString& path, CString& snapshot, bool& usedDefaults);
}
