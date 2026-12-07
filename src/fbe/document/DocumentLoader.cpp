#include "stdafx.h"
#include "../../common/diagnostics/TraceZone.h"
#include "DocumentLoader.h"
#include "../StartupTrace.h"
#include "DocumentOpenSource.h"
#include "..\apputils.h"
#include "..\FBDoc.h"

DocumentOpenSource DocumentOpenSource::Normal(const CString& path)
{
	DocumentOpenSource source;
	source.location.storagePath = path;
	return source;
}

bool DocumentLoader::Load(FB::Doc& document, HWND parent, const DocumentOpenSource& source)
{
    FBE_TRACE_ZONE("FB2.OpenDocument");
	StartupTrace::ScopedOperation operation(StartupTrace::Operation::Load);
	const bool loaded = !source.rawBytes.empty()
		? document.Load(parent, source.location.storagePath,
			source.IsArchive() ? source.location.entryPath : source.location.storagePath, source.rawBytes)
		: document.Load(parent, source.location.storagePath);
	if (loaded) operation.Succeeded();
	return loaded;
}
