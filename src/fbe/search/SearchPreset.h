#pragma once

#include <atlstr.h>
#include "SearchTypes.h"

namespace FbeSearchPresets
{
// The context determines which document representation the preset searches.
enum class SearchUiContext
{
    Design,
    Source
};
enum class SearchPresetCategory
{
    Whitespace, Punctuation, Typography, DashesNumbers, Ocr, Proofreading, Names,
    XmlFormatting, Fb2Structure, LinksNotes, ImportArtifacts, Diagnostics
};

enum class SearchPresetSafety
{
    SafeReplace,
    ReviewOnly
};

struct SearchPreset
{
    CString id;
    CString name;
    CString description;
    CString findText;
    CString replacementText;
    bool hasReplacement;
    bool regexp;
    bool matchCase;
    bool wholeWord;
    bool unicodeProperties;
    SearchUiContext context;
    SearchPresetCategory category;
    SearchPresetSafety safety;
    bool builtIn;
    bool hasXmlMode = false;
    AU::Search::XmlSearchMode xmlMode = AU::Search::XmlSearchMode::Text;
    bool xmlMultiline = true;
    bool xmlDotAll = false;

    SearchPreset()
        : hasReplacement(false), regexp(false), matchCase(false), wholeWord(false),
          unicodeProperties(false), context(SearchUiContext::Design), category(SearchPresetCategory::Whitespace), safety(SearchPresetSafety::ReviewOnly), builtIn(false) {}
};
}
