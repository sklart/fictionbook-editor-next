#include "stdafx.h"
#include "ReplacementPreflight.h"

ReplacementPreflightResult CheckReplacementRange(MSHTML::IHTMLTxtRangePtr range, bool regexp)
{
	if (!regexp)
		return ReplacementPreflightResult::Allowed;
	if (!range)
		return ReplacementPreflightResult::CrossParagraph;
	try
	{
		CString html(static_cast<LPCWSTR>(_bstr_t(range->htmlText)));
		html.MakeUpper();
		const int closedParagraph = html.Find(L"</P>");
		// MSHTML can wrap a hit covering exactly one paragraph in a full
		// <P>...</P> pair. A subsequent paragraph opener crosses a boundary.
		return closedParagraph >= 0 &&
			(html.Find(L"<P>", closedParagraph + 4) >= 0 || html.Find(L"<P ", closedParagraph + 4) >= 0)
			? ReplacementPreflightResult::CrossParagraph
			: ReplacementPreflightResult::Allowed;
	}
	catch (const _com_error&)
	{
		return ReplacementPreflightResult::CrossParagraph;
	}
}
