"""Presentation of the complete method contracts in the Russian and English help."""
from __future__ import annotations

import re


CONTROLLER_ONLY = set("""
OpenDocument CloseCurrentDocument NewDocument ExitApplication RunDocumentScript RunDocumentScriptEx ImportDocument
""".lower().split())
WITHOUT_BOOK = set("""
GetScriptingApiVersion HasScriptingMethod GetScriptingCapabilities GetCurrentScriptPath
GetCurrentScriptDirectory GetCurrentScriptName GetCurrentScriptId GetScriptsRootDirectory
GetInterfaceLanguage GetCurrentViewMode IsDocumentModified GetDocumentFilePath GetDocumentFileName
GetDocumentDirectory GetStylePath GetProgramVersion GetUUID GetNBSP IsFastMode GetViewWidth
GetViewHeight GetImageDimsByPath GetImageDimsByData GetLastSourceDiagnostic GetDocumentInfo
GetDocumentLocation OpenDocument CloseCurrentDocument NewDocument IsDocumentOpen ExitApplication
ValidateXML ValidateXMLDocument ValidateSourceText CanUndo CanRedo
MsgBox AskYesNo InputBox InputBoxEx GetModalResult SelectOpenFile SelectSaveFile SelectFolder
ShowMessage SelectFromList SelectMultipleFromList ChooseColor ShowForm ShowTable ShowTextReport
ShowPreview GetClipboardText SetClipboardText GetClipboardHtml SetClipboardHtml
SetStatusBarText PushStatusBarText PopStatusBarText ClearStatusBarText BeginProgress SetProgress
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
    InflateParagraphs inflateBlock SetStyleEx FindText FindAllText ReplaceText ReplaceAllText
    CountMatches GoToElement
    """.lower().split()),
    "description": set("GenrePopup GetExtendedStyle DescShowElement DescShowMenu".lower().split()),
    "visual": set("""
    RunDocumentScript RunDocumentScriptEx BeginUndoUnit EndUndoUnit BeginDocumentUpdate EndDocumentUpdate SelectElement
    RenameBinary SetCoverImage RemoveCoverImage
    """.lower().split()),
    "source": {"gotosourceposition"},
}
PARAMETER_TYPES = {
    "doc": "MSXML DOMDocument", "first": "String / MSHTML HTMLElement", "second": "String / MSHTML HTMLElement",
    "element": "MSHTML HTMLElement",
    "line": "Integer", "column": "Integer", "overwrite": "Boolean",
}
OPTIONAL_DEFAULTS = {
    "optionsJson": "`{}`", "mode": "`abort`", "overwrite": "`false`", "algorithm": "SHA-256", "action": "`XML`",
}
RELATED = re.compile(r'(?m)^(?:См\. также|See also) · .+$')


def article_contract(block: str, key: str, signature: str, category: str, related: list[str], locale: str, texts: dict) -> str:
    """Keep authored constraints and code while giving both full editions the same delivery order."""
    header = re.search(r'(?m)^### ', block)
    if not header:
        raise ValueError(f"No heading for scripting article {key}")
    block = block[:header.start()] + "#" + block[header.start():]
    category_link = f"[{texts['categories'][category]}](#category-{category})"
    back = f"{texts['back_to_category']} · {category_link}"
    if locale not in {"ru-RU", "en-US"}:
        return block.rstrip() + "\n\n" + back

    ru = locale == "ru-RU"
    yes, no = ("Да", "Нет") if ru else ("Yes", "No")
    labels = {
        "body": "Тело" if ru else "Body",
        "description": "Описание" if ru else "Description",
        "visual": "Тело, Описание" if ru else "Body, Description",
        "source": "Код" if ru else "Source",
    }
    view = next((labels[mode] for mode, keys in VIEWS.items() if key in keys),
                "Без отдельного ограничения" if ru else "No separate restriction")
    if ru:
        child = "В расширенном дочернем запуске"
        ordinary = child if key in {"rundocumentscriptex", "setscriptresult"} else (no if key in CONTROLLER_ONLY else yes)
        batch = no if key == "setscriptresult" else yes
        context = f"""**Контекст выполнения**

| Обычный .js | Управляющий .batch.js | Без открытой книги | Представления |
|---|---|---|---|
| {ordinary} | {batch} | {yes if key in WITHOUT_BOOK else no} | {view} |
"""
        exception = "[Ограничения неинтерактивного запуска](#document-controller-scripts)"
        param_heading, required, empty, own_default = "Параметры", "Обязательный", "Параметров нет.", "См. ограничения"
        example_label, related_label = "Пример → результат", "См. также"
    else:
        child = "In an extended child invocation"
        ordinary = child if key in {"rundocumentscriptex", "setscriptresult"} else (no if key in CONTROLLER_ONLY else yes)
        batch = no if key == "setscriptresult" else yes
        context = f"""**Execution context**

| Ordinary .js | Batch .batch.js | Without an open book | Views |
|---|---|---|---|
| {ordinary} | {batch} | {yes if key in WITHOUT_BOOK else no} | {view} |
"""
        exception = "[Unattended child script restrictions](#document-controller-scripts)"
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
    additions = [f"{category_link} · {exception}", context.rstrip()]
    if parameter_section:
        additions.append(parameter_section)
    block = block[:metadata.end()] + "\n\n" + "\n\n".join(additions) + block[metadata.end():]
    script_type = ".batch.js" if key in CONTROLLER_ONLY else ".js"
    block = block.replace(f"**{example_label}**", f"**{example_label}** · `{script_type}`", 1)
    if not relations:
        links = " · ".join(f"[`{name}`](#api-{name.lower()})" for name in related)
        relations = [f"{related_label} · {links}"]
    return block.rstrip() + "\n\n" + "\n\n".join(relations) + "\n\n" + back
