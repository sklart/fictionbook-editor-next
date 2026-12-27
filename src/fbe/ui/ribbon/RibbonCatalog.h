#pragma once

#include "../../resource.h"
#include "../../res1.h"

namespace FbeRibbon
{
enum class Tab
{
    File, Home, Structure, Insert, Review, Scripts, View, Help, Table, Source, Description, Links, Count
};

struct Text
{
    LPCWSTR key;
    LPCWSTR fallback;
};

inline constexpr Text TabLabels[] = {
    {L"fbe.ribbon.tab.file", L"File"}, {L"fbe.ribbon.tab.home", L"Home"},
    {L"fbe.ribbon.tab.structure", L"Structure"}, {L"fbe.ribbon.tab.insert", L"Insert"},
    {L"fbe.ribbon.tab.review", L"Find and check"}, {L"fbe.ribbon.tab.scripts", L"Scripts"},
    {L"fbe.ribbon.tab.view", L"View"}, {L"fbe.ribbon.tab.help", L"Help"},
    {L"fbe.ribbon.tab.table", L"Table"}, {L"fbe.ribbon.tab.source", L"XML"},
    {L"fbe.ribbon.tab.description", L"Description"}, {L"fbe.ribbon.tab.links", L"Links and images"}
};
static_assert(_countof(TabLabels) == static_cast<size_t>(Tab::Count));

struct Command
{
    UINT id;
    bool toggle = false;
    bool needsDocument = true;
    bool large = false;
};

constexpr Command Primary(UINT id, bool toggle = false, bool needsDocument = true)
{
    return {id, toggle, needsDocument, true};
}

struct Group
{
    Tab tab;
    Text label;
    std::initializer_list<Command> commands;
};

inline constexpr std::initializer_list<Command> DocumentViews = {
    Primary(ID_VIEW_DESC, true), Primary(ID_VIEW_BODY, true), Primary(ID_VIEW_SOURCE, true)
};

inline const Group Groups[] = {
    {Tab::File, {L"fbe.ribbon.group.documents", L"Documents"}, {
        Primary(ID_FILE_OPEN, false, false), Primary(ID_FILE_SAVE), {ID_FILE_NEW, false, false}, {ID_FILE_SAVE_AS}, {ID_FILE_CLOSE}}},
    {Tab::File, {L"fbe.ribbon.group.fb2", L"FB2 files"}, {{ID_FILE_MERGE_FB2, false, false}, {ID_FILE_SPLIT_FB2}}},
    {Tab::Home, {L"fbe.ribbon.group.modes", L"Document views"}, DocumentViews},
    {Tab::Home, {L"fbe.ribbon.group.clipboard", L"Clipboard"}, {Primary(ID_EDIT_PASTE), {ID_EDIT_CUT}, {ID_EDIT_COPY}, {ID_EDIT_PASTE_TEXT}}},
    {Tab::Home, {L"fbe.ribbon.group.format", L"Formatting"}, {
        {ID_EDIT_BOLD, true}, {ID_EDIT_ITALIC, true}, {ID_EDIT_STRIK, true},
        {ID_EDIT_SUP, true}, {ID_EDIT_SUB, true}, {ID_EDIT_CODE, true}}},
    {Tab::Home, {L"fbe.ribbon.group.styles", L"Styles"}, {{ID_STYLE_NORMAL}, {ID_STYLE_SUBTITLE}, {ID_STYLE_TEXTAUTHOR}}},
    {Tab::Home, {L"fbe.ribbon.group.history", L"History"}, {{ID_EDIT_UNDO}, {ID_EDIT_REDO}}},
    {Tab::Structure, {L"fbe.ribbon.group.sections", L"Structure"}, {
        Primary(ID_EDIT_ADD_BODY), {ID_EDIT_ADD_TITLE}, {ID_STYLE_SUBTITLE}, {ID_EDIT_ADD_EPIGRAPH}, {ID_EDIT_ADD_ANN}, {ID_EDIT_ADD_TA}}},
    {Tab::Structure, {L"fbe.ribbon.group.containers", L"Containers"}, {
        Primary(ID_EDIT_SPLIT), {ID_EDIT_CLONE}, {ID_EDIT_MERGE}, {ID_EDIT_REMOVE_OUTER_SECTION}}},
    {Tab::Insert, {L"fbe.ribbon.group.images", L"Images"}, {
        Primary(ID_EDIT_INS_IMAGE), {ID_EDIT_INS_INLINEIMAGE}, {ID_EDIT_ADD_IMAGE}, {ID_EDIT_ADDBINARY}}},
    {Tab::Insert, {L"fbe.ribbon.group.links", L"Links"}, {Primary(ID_STYLE_LINK), {ID_STYLE_NOTE}, {ID_STYLE_NOLINK}}},
    {Tab::Insert, {L"fbe.ribbon.group.blocks", L"Blocks"}, {Primary(ID_INSERT_TABLE), {ID_EDIT_INS_POEM}, {ID_EDIT_INS_CITE}}},
    {Tab::Review, {L"fbe.ribbon.group.search", L"Search"}, {Primary(ID_EDIT_FIND), Primary(ID_EDIT_REPLACE), {ID_EDIT_FINDNEXT}, {ID_VIEW_FIND_RESULTS, true}}},
    {Tab::Review, {L"fbe.ribbon.group.validation", L"Check"}, {Primary(ID_FILE_VALIDATE), {ID_FILE_QUALITY_CHECK}, {ID_TOOLS_WORDS}, {ID_TOOLS_SPELLCHECK}}},
    {Tab::Scripts, {L"fbe.ribbon.group.scripts", L"Scripts"}, {
        Primary(ID_LAST_SCRIPT), {ID_TOOLS_REFRESH_SCRIPTS, false, false}, {ID_VIEW_SCRIPT_TOOLBARS_MANAGE, false, false}}},
    {Tab::View, {L"fbe.ribbon.group.modes", L"Document views"}, DocumentViews},
    {Tab::View, {L"fbe.ribbon.group.panels", L"Panels"}, {{ID_VIEW_TREE, true}, {ID_VIEW_FIND_RESULTS, true}, {ID_VIEW_STATUS_BAR, true, false}}},
    {Tab::View, {L"fbe.ribbon.group.preferences", L"Preferences"}, {{ID_VIEW_OPTIONS, false, false}}},
    {Tab::Help, {L"fbe.ribbon.group.help", L"Help"}, {{ID_APP_ABOUT, false, false}, {ID_HELP_SCRIPTING_API, false, false}, {ID_TOOLS_DIAGNOSTIC_TRACE, false, false}}},
    {Tab::Table, {L"fbe.ribbon.group.rows", L"Rows"}, {{ID_TABLE_INSERT_ROW_ABOVE}, {ID_TABLE_INSERT_ROW_BELOW}, {ID_TABLE_DELETE_ROW}}},
    {Tab::Table, {L"fbe.ribbon.group.columns", L"Columns"}, {{ID_TABLE_INSERT_COLUMN_LEFT}, {ID_TABLE_INSERT_COLUMN_RIGHT}, {ID_TABLE_DELETE_COLUMN}}},
    {Tab::Table, {L"fbe.ribbon.group.cells", L"Cells"}, {{ID_TABLE_MAKE_HEADER_CELLS}, {ID_TABLE_MAKE_NORMAL_CELLS}, {ID_TABLE_DELETE_TABLE}}},
    {Tab::Source, {L"fbe.ribbon.group.search", L"Search"}, {Primary(ID_EDIT_FIND), {ID_EDIT_FINDNEXT}, {ID_EDIT_REPLACE}}},
    {Tab::Source, {L"fbe.ribbon.group.navigation", L"Navigation"}, {{ID_GOTO_MATCHTAG}, {ID_GOTO_WRONGTAG}, {ID_FILE_VALIDATE}}},
    {Tab::Description, {L"fbe.ribbon.group.clipboard", L"Clipboard"}, {{ID_EDIT_CUT}, {ID_EDIT_COPY}, {ID_EDIT_PASTE}}},
    {Tab::Description, {L"fbe.ribbon.group.validation", L"Check"}, {Primary(ID_FILE_VALIDATE), {ID_FILE_SAVE}}},
    {Tab::Links, {L"fbe.ribbon.group.links", L"Links"}, {{ID_GOTO_FOOTNOTE}, {ID_GOTO_REFERENCE}, {ID_STYLE_NOLINK}}},
    {Tab::Links, {L"fbe.ribbon.group.images", L"Images"}, {{ID_EDIT_ADD_IMAGE}, {ID_EDIT_INS_INLINEIMAGE}}}
};

inline const Command* FindCommand(UINT id)
{
    for (const auto& group : Groups)
        for (const auto& command : group.commands)
            if (command.id == id) return &command;
    return nullptr;
}

inline constexpr UINT DefaultQuickAccess[] = {ID_FILE_OPEN, ID_FILE_SAVE, ID_EDIT_UNDO, ID_EDIT_REDO};
inline constexpr size_t MaxQuickAccess = 8;
}
