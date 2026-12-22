#include "stdafx.h"
#include "Splitter.h"

CSplitter::CSplitter()
{
	Init();
}

CSplitter::CSplitter(const CString& isAlphaExceptions) : m_isAlphaExceptions(isAlphaExceptions)
{
	Init();
	for (int i=0; i<isAlphaExceptions.GetLength(); i++)
		isAlpha[isAlphaExceptions[i]] = 1;
}

void CSplitter::Init()
{
	// prepare cache array
	for (size_t i = 0; i < _countof(isAlpha); ++i)
		isAlpha[i] = (iswalpha(static_cast<wint_t>(i)) != 0 || iswdigit(static_cast<wint_t>(i)) != 0) ? 1 : 0;
}

void CSplitter::Split(CString *src, CWords *words)
{
	int j=0, size = src->GetLength();
	words->RemoveAll();
	for (int i=0; i<size; i++)
	{
		if (!isAlpha[src->GetAt(i)])
		{
			if (i-j) words->Add(j,src->Mid(j, i-j));
			j=i+1;
		}
		// add last word
		else if (i+1==size) words->Add(j,src->Mid(j, i-j+1));
	}
}
