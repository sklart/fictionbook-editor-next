"""Execution context and article layout shared by all help editions."""
from __future__ import annotations

import re


CONTROLLER_ONLY = set("""
OpenDocument CloseCurrentDocument CloseDocument NewDocument RunDocumentScript ImportDocument
""".lower().split())
# Calls with a usable result after a controller closes the current book.
WITHOUT_BOOK = set("""
GetScriptingApiVersion HasScriptingMethod GetScriptingCapabilities GetCurrentScriptPath
GetCurrentScriptDirectory GetCurrentScriptName GetCurrentScriptId GetScriptsRootDirectory
GetInterfaceLanguage GetCurrentViewMode IsDocumentModified GetDocumentFilePath GetDocumentFileName
GetDocumentDirectory GetStylePath GetProgramVersion GetUUID GetNBSP IsFastMode GetViewWidth
GetViewHeight GetImageDimsByPath GetImageDimsByData GetBinarySize SaveBinary
GenrePopup GetExtendedStyle DescShowElement DescShowMenu GetLastSourceDiagnostic GetDocumentInfo
GetDocumentLocation OpenDocument CloseCurrentDocument CloseDocument NewDocument IsDocumentOpen ExitApplication
ValidateXML ValidateXMLDocument CanUndo CanRedo
MsgBox AskYesNo InputBox InputBoxEx GetModalResult SelectOpenFile SelectFile SelectFiles SelectSaveFile SelectFolder
ShowForm ShowTable ShowTextReport ShowPreview
SetStatusBarText BeginProgress SetProgress
IsProgressCancelled EndProgress GetScriptSetting SetScriptSetting RemoveScriptSetting ClearScriptSettings
ReadTextFile WriteTextFile WriteTextFileEx FileExists DirectoryExists CreateDirectory CombinePath
GetFileName GetDirectoryName GetExtension GetTempDirectory GetTempFileName ListFiles ListDirectories
CopyFile MoveFile GetFileInfo GetFileHash AreSameFile AreSameDirectory ListScripts GetScriptInfo
IsBatchMode GetScriptArguments InspectDocumentFile GetImportFormats GetExportFormats
ImportDocument ConvertFile IsDiagnosticTraceEnabled TraceScript GetLocalizedString LogMessage
GetLastScriptingError ClearLastScriptingError
""".lower().split())

VIEWS = {
    "body": set("""
    FindText FindAllText ReplaceText ReplaceAllText
    CountMatches GoToElement
    """.lower().split()),
    "visual": set("""
    RunDocumentScript RunDocumentScriptEx SelectElement BeginUndoUnit EndUndoUnit
    GetBinaryInfo GenerateUniqueBinaryId AddBinaryFromFile ReplaceBinaryFromFile RemoveBinary SaveAllBinaries
    ListBinaries GetBinaryReferences GetBinaryHash FindDuplicateBinaries GetCoverImage
    RenameBinary SetCoverImage RemoveCoverImage
    """.lower().split()),
    "source": {"gotosourceposition"},
}
DOM_ARGUMENT = {"beginundounit", "endundounit", "inflateblock", "inflateparagraphs", "setstyleex", "selectelement"}
CHILD_ONLY = {"setscriptresult"}
CONTROLLER_OR_CHILD = {"rundocumentscriptex"}
APPLIED_SOURCE_REQUIRED = {"savedocument", "savedocumentas", "savecurrentdocument", "savecurrentdocumentas"}
# ExternalHelper::BatchRestrictedMethod applies before argument dispatch,
# including to SaveBinary(..., false) and methods that have no dialog.
BLOCKED_UNATTENDED = set("""
GenrePopup MsgBox AskYesNo SaveBinary DescShowMenu InputBox
SelectOpenFile SelectFile SelectFiles SelectSaveFile SelectFolder InputBoxEx BeginProgress
SaveAllBinaries ShowMessage SelectFromList SelectMultipleFromList ChooseColor
SaveCurrentDocument SaveCurrentDocumentAs SaveDocumentCopy SaveSerializedDocumentCopy
SaveDocument SaveDocumentAs RunDocumentScript RunDocumentScriptEx ImportDocument ExportDocument
OpenDocument CloseCurrentDocument CloseDocument NewDocument ExitApplication
ShowForm ShowTable ShowTextReport ShowPreview
""".lower().split())
# These calls use the progress resource of the current script context.
# A noninteractive child cannot acquire it because BeginProgress is blocked.
UNATTENDED_NEEDS_PROGRESS = {"setprogress", "isprogresscancelled", "endprogress"}
PARAMETER_TYPES = {
    "doc": "MSXML DOMDocument", "first": "String / MSHTML HTMLElement", "second": "String / MSHTML HTMLElement",
    "element": "MSHTML HTMLElement",
    "line": "Integer", "column": "Integer", "overwrite": "Boolean",
}
OPTIONAL_DEFAULTS = {
    "optionsJson": "`{}`", "mode": "`abort`", "overwrite": "`false`", "algorithm": "SHA-256", "action": "`XML`",
}
RELATED = re.compile(r'(?m)^(?:См\. также|See also) · .+$')


def execution_context(key: str, words: dict) -> str:
    labels = words["availability"]
    body, description, source = labels["views"]
    views = {"body": [body], "visual": [body, description], "source": [source]}
    allowed_views = next((views[mode] for mode, keys in VIEWS.items() if key in keys), labels["views"])
    if key in APPLIED_SOURCE_REQUIRED:
        allowed_views = [body, description, f"{source} ({labels['applied']})"]
    elif key == "mergesections":
        allowed_views = [body, description, f"{source} ({labels['section_ids_only']})"]
    view = ", ".join(allowed_views)
    if key in DOM_ARGUMENT:
        view += f" ({labels['mshtml']})"
    ordinary = (labels["child"] if key in CHILD_ONLY | CONTROLLER_OR_CHILD
                else labels["no"] if key in CONTROLLER_ONLY else labels["yes"])
    batch = labels["no"] if key in CHILD_ONLY else labels["yes"]
    unattended = labels["yes"]
    if key in BLOCKED_UNATTENDED:
        unattended = labels["blocked"]
    elif key in UNATTENDED_NEEDS_PROGRESS:
        unattended = labels["progress"]
    without_book = labels["yes"] if key in WITHOUT_BOOK else labels["no"]
    row = f"| {ordinary} | {batch} | {without_book} | {view} | {unattended} |"
    return "\n".join([f"**{labels['title']}**", "", "| " + " | ".join(labels["columns"]) + " |",
                      "|---|---|---|---|---|", row])


def article_contract(block: str, key: str, signature: str, category: str, related: list[str], locale: str, texts: dict) -> str:
    """Keep authored constraints and code while giving both full editions the same delivery order."""
    header = re.search(r'(?m)^### ', block)
    if not header:
        raise ValueError(f"No heading for scripting article {key}")
    block = block[:header.start()] + "#" + block[header.start():]
    category_link = f"[{texts['categories'][category]}](#category-{category})"
    back = f"{texts['back_to_category']} · {category_link}"
    context = execution_context(key, texts)
    if locale not in {"ru-RU", "en-US"}:
        metadata = re.search(r'(?m)^DISPID \d+[^\n]*', block)
        if not metadata:
            raise ValueError(f"No DISPID for {key}")
        return (block[:metadata.end()] + "\n\n" + context + block[metadata.end():].rstrip()
                + "\n\n" + back)

    ru = locale == "ru-RU"
    if ru:
        param_heading, required, empty, own_default = "Параметры", "Обязательный", "Параметров нет.", "См. ограничения"
        example_label, related_label = "Пример → результат", "См. также"
    else:
        param_heading, required, empty, own_default = "Parameters", "Required", "No parameters.", "See limitations"
        example_label, related_label = "Example and result", "See also"
    # Existing detailed parameter tables are authoritative. For positional
    # signatures without a table, project the names and optionality into one.
    parameter_section = ""
    existing_table = bool(re.search(r'(?m)^\| (?:Параметр|Parameter) \|', block))
    if not existing_table:
        args = signature.split("(", 1)[1][:-1]
        optional = set(re.findall(r"\w+", args.split("[", 1)[1])) if "[" in args else set()
        names = re.findall(r"\w+", args)
        if names:
            columns = "| Имя | Тип | Значение по умолчанию |" if ru else "| Name | Type | Default |"
            rows = []
            for name in names:
                kind = PARAMETER_TYPES.get(name, "String")
                if name.endswith("Json"):
                    kind = "JSON (String)"
                default = OPTIONAL_DEFAULTS.get(name, own_default) if name in optional else required
                rows.append(f"| `{name}` | {kind} | {default} |")
            parameter_section = "\n".join([f"**{param_heading}**", "", columns, "|---|---|---|", *rows])
        else:
            parameter_section = f"**{param_heading}**"
            if empty not in block:
                parameter_section += f"\n\n{empty}"
    else:
        block = re.sub(r'(?m)^\| (?:Параметр|Parameter) \|', lambda match: f"**{param_heading}**\n\n{match[0]}", block, count=1)

    relations = RELATED.findall(block)
    block = RELATED.sub("", block)
    metadata = re.search(r'(?m)^DISPID \*\*\d+\*\*[^\n]*', block)
    if not metadata:
        raise ValueError(f"No DISPID for {key}")
    conventions = f"[{texts['script_types']}](#script-types)"
    additions = [f"{category_link} · {conventions}", context]
    if parameter_section:
        additions.append(parameter_section)
    block = block[:metadata.end()] + "\n\n" + "\n\n".join(additions) + block[metadata.end():]
    script_type = ".batch.js" if key in CONTROLLER_ONLY | CONTROLLER_OR_CHILD else ".js"
    block = block.replace(f"**{example_label}**", f"**{example_label}** · `{script_type}`", 1)
    if not relations:
        links = " · ".join(f"[`{name}`](#api-{name.lower()})" for name in related)
        relations = [f"{related_label} · {links}"]
    return block.rstrip() + "\n\n" + "\n\n".join(relations) + "\n\n" + back
