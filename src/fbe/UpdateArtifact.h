#pragma once

#include "stdafx.h"
#include "..\\common\\DeploymentContext.h"

// Keep release artifact selection independent from the updater UI and network
// code.  Command-line diagnostics and the updater both use this production
// selector, so a portable build cannot silently fall back to setup.exe.
struct UpdateArtifact
{
	enum class Kind { Setup, Portable };
	Kind kind;
	CString fileName;
	CString manifestUrlElement;
	CString manifestSha256Element;
};

inline constexpr bool IsX64UpdateClient()
{
#ifdef _WIN64
	return true;
#else
	return false;
#endif
}

inline UpdateArtifact SelectUpdateArtifact(
	DeploymentContext::Mode mode,
	const CString& assetVersion)
{
	const bool portable = mode == DeploymentContext::Mode::Portable;
	UpdateArtifact artifact = {};
	artifact.kind = portable ? UpdateArtifact::Kind::Portable : UpdateArtifact::Kind::Setup;
	const wchar_t* nameFormat;
	if (IsX64UpdateClient())
		nameFormat = portable ? L"FictionBookEditorNext-%s-x64-portable.zip" : L"FictionBookEditorNext-%s-x64-setup.exe";
	else
		nameFormat = portable ? L"FictionBookEditorNext-%s-win32-portable.zip" : L"FictionBookEditorNext-%s-win32-setup.exe";
	artifact.fileName.Format(nameFormat, assetVersion.GetString());
	artifact.manifestUrlElement = portable ? L"PortableUrl" : L"SetupUrl";
	artifact.manifestSha256Element = portable ? L"PortableSHA256" : L"SetupSHA256";
	return artifact;
}
