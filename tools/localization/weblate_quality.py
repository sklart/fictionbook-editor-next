"""Проверки изменённых переводов по формату и ресурсу."""
from collections import Counter
import json
from pathlib import Path
import re
import sys
import unicodedata


PRINTF = re.compile(
    r"%%|%(?:\d+\$)?[-+#0']*(?:\d+|\*(?:\d+\$)?)?"
    r"(?:\.(?:\d+|\*(?:\d+\$)?))?(?:I64|I32|ll|hh|[hljztLIw])?[cCdiouXxEeFfGgAaSsnp]"
    r"(?![A-Za-z])"
)
POSITIONAL = re.compile(r"%[1-9]\d*(?:![A-Za-z0-9.]+!)?(?![\w$])")
NSIS = re.compile(r"""\$\$|\$\\[rnt"'\\]|(?:\$\{[A-Za-z_][A-Za-z0-9_]*\}|\$\([A-Za-z_][A-Za-z0-9_.-]*\)|\$[A-Za-z_0-9][A-Za-z_0-9]*)""")
TAG = re.compile(r"</?[A-Za-z][A-Za-z0-9:_-]*(?:\s+[^<>]*?)?\s*/?>")
ENCODED_TAG = re.compile(r"&(?:lt|#0*60|#x0*3c);|<!--|<\?", re.IGNORECASE)
ENCODED_AMPERSAND = re.compile(r"&(?:amp|#0*38|#x0*26);", re.IGNORECASE)
ENCODED_TEXT = re.compile(r"&(?:amp|lt|gt|quot|apos|#0*(?:38|60|62|34|39)|#x0*(?:26|3c|3e|22|27));", re.IGNORECASE)
ENTITY = re.compile(r"&(?:[A-Za-z][A-Za-z0-9]+|#[0-9]+|#x[0-9a-f]+);", re.IGNORECASE)
PRESET_PREFIX = re.compile(
    r"^(?:Search template|Шаблон поиска|Поиск|Шаблон пошуку|Пошук|Suchvorlage|"
    r"Modèle de recherche|Plantilla de búsqueda|Modello di ricerca|Szablon wyszukiwania|"
    r"Modelo de pesquisa|Zoeksjabloon|Vyhledávací šablona|Шаблон за търсене)\s*:", re.IGNORECASE
)
MOJIBAKE = re.compile(r"(?:[ÐÑ][\u0080-\u00bf]){2,}|(?:[РС][\u0400-\u045f\u00a0-\u00bf]){4,}|Ã[\u0080-\u00bf]|â[€\u0080-\u00bf]")

PROTECTED_NAMES = re.compile(
    r"(?<!\w)(?:FictionBook Editor Next|FictionBook Validator Next|FictionBook Editor|"
    r"FictionBook Validator|FB Editor Next|FBE Next|FB2|FB3|EPUB|DOCX|HTML|XML|XSD|XPath|Base64)(?!\w)"
)


def protected_names(value):
    return set(PROTECTED_NAMES.findall(value))


def mnemonic_error(policy, value, previous=None):
    if not (policy["mnemonicsInSource"] or policy.get("mnemonicGroup")):
        return False
    actual = mnemonic_chars(value.partition("\t")[0])
    required = policy["mnemonicsInSource"]
    if previous is not None:
        # Сохраняем число назначенных клавиш, включая локализованные исключения.
        required = len(mnemonic_chars(previous.partition("\t")[0]))
    return bool(ENCODED_AMPERSAND.search(value)) or None in actual or len(actual) != required


def format_signature(value):
    tokens = PRINTF.findall(value)
    rest = PRINTF.sub("", value)
    positional_printf = [token for token in tokens if re.match(r"%\d+\$", token)]
    ordered = [token for token in tokens if token not in positional_printf]
    return ordered, Counter(positional_printf), Counter(POSITIONAL.findall(rest))


def mnemonic_chars(value):
    chars = []
    index = 0
    while index < len(value):
        if value[index] == "&":
            index += 1
            if index < len(value) and value[index] == "&":
                index += 1
                continue
            chars.append(value[index].casefold() if index < len(value) and value[index].isalnum() else None)
        index += 1
    return chars


def preset_placeholder(source, value):
    return bool(PRESET_PREFIX.search(value.strip())) or value.strip() == source.strip()


def plain_ampersands(value):
    return ENTITY.sub("", value).replace("&&", "").count("&")


def checks(spec, key, detail, source, resource_mnemonics=False):
    if spec['component'] == 'genres':
        return {'format': 'genre-label', 'genreId': key.removeprefix('genre.name.') if key.startswith('genre.name.') else None,
                'markup': 'plain-text', 'mnemonicsInSource': 0, 'shortcutSuffix': False, 'warnOnLength': False}
    kind = detail.get("kind")
    mnemonic_kinds = {"POPUP", "MENUITEM", "CAPTION", "TEXT", "CONTROL"}
    if resource_mnemonics:
        mnemonic_kinds.update({"PUSHBUTTON", "DEFPUSHBUTTON", "LTEXT", "GROUPBOX"})
    if kind in mnemonic_kinds:
        mnemonic = len(mnemonic_chars(source))
    else:
        mnemonic = 0
    result = {"mnemonicsInSource": mnemonic, "shortcutSuffix": "\t" in source and kind == "MENUITEM",
              "format": "nsis" if spec["component"] == "installer" else "plain",
              "markup": "plain-text", "warnOnLength": bool(detail.get("resource") or detail.get("resourceId"))}
    if result["format"] == "plain" and any(format_signature(source)):
        result["format"] = "printf-and-positional"
    if key.startswith("fbe.menu.idr_mainframe.popup."):
        result["mnemonicGroup"] = "IDR_MAINFRAME"
    elif kind == "MENUITEM" and key.startswith("fbe.menu."):
        result["mnemonicGroup"] = key.rsplit(".", 1)[0]
    return result


def nsis_signature(value):
    tokens = NSIS.findall(value)
    variables = Counter(token for token in tokens if token.startswith(("${", "$(")) or token[1:2].isalnum())
    controls = tuple(token for token in tokens if token in (r"$\r", r"$\n", r"$\t"))
    return variables, controls


def nsis_safe(value):
    # Перевод остаётся внутри одного quoted LangString. Многострочные данные
    # допустимы только как продолжение той же строки по синтаксису NSIS.
    tail = NSIS.sub("", value)
    return ('"' not in tail and "$" not in tail and "\r" not in tail
            and not value.endswith("\\")
            and all(line.rstrip().endswith("\\") for line in value.split("\n")[:-1]))


def validate_translation(detail, source, value, previous=None, previous_source=None):
    errors, warnings = [], []
    policy = detail["checks"]
    if policy["format"] == "genre-label":
        from genre_catalogs import label_error
        error = label_error(value, policy["genreId"])
        if not error and ENCODED_AMPERSAND.search(value):
            error = "используйте буквальный амперсанд в подписи жанра"
        return ([error] if error else []), warnings
    reference = source if not previous or (previous_source is not None and previous_source != source) else previous
    missing_names = protected_names(reference) - protected_names(value)
    if missing_names:
        errors.append("изменено защищённое название: " + ", ".join(sorted(missing_names)))
    if any(unicodedata.category(char) in {"Cc", "Cs"} and char not in "\r\n\t" for char in value):
        errors.append("недопустимый управляющий символ")
    if "\ufffd" in value or MOJIBAKE.search(value):
        errors.append("признаки повреждённой кодировки")
    if policy["format"] == "nsis":
        if not nsis_safe(value):
            errors.append("недопустимое экранирование NSIS")
        # Управляющие последовательности могут отличаться в имеющейся локали.
        reference = previous if previous and (previous_source is None or previous_source == source) else source
        if nsis_signature(value) != nsis_signature(reference) or value.count("\n") > reference.count("\n"):
            errors.append("изменены переменные или управляющие последовательности NSIS")
    else:
        if format_signature(source) != format_signature(value):
            errors.append("изменены тип, количество, формат или порядок аргументов")
        if detail.get("catalog", "").endswith(("/app-ui/catalog.json", "/plugin-ui/catalog.json")):
            # В генераторе RC2 существующие escape-последовательности сохраняются.
            # Запрещаем обратный слеш у границы литерала и перед экранированной кавычкой.
            if re.search(r'\\(?:["\r\n]|$)', value):
                errors.append("недопустимая обратная косая черта в литерале RC2")
    if re.search(r"\|\*\.", source):
        reference_filter = (previous or source).split("|")
        translated_filter = value.split("|")
        if (len(reference_filter) != len(translated_filter)
                or reference_filter[1::2] != translated_filter[1::2]
                or bool(reference_filter[-1]) != bool(translated_filter[-1])
                or any(not label for label in translated_filter[:-1:2])):
            errors.append("изменены маски или границы фильтра файлов")
    if Counter(TAG.findall(value)) != Counter(TAG.findall(source)):
        errors.append("изменены технические теги или атрибуты")
    if ENCODED_TAG.search(value) and not ENCODED_TAG.search(source):
        errors.append("добавлена закодированная разметка")
    if Counter(ENCODED_AMPERSAND.findall(value)) - Counter(ENCODED_AMPERSAND.findall(source)):
        errors.append("добавлен HTML-экранированный амперсанд")
    elif Counter(ENCODED_TEXT.findall(value)) - Counter(ENCODED_TEXT.findall(source)):
        errors.append("добавлен HTML-экранированный специальный символ")
    amp_reference = previous if previous is not None and (previous_source is None or previous_source == source) else source
    if amp_reference.count("&&") != value.count("&&"):
        errors.append("изменено количество двойных амперсандов")
    if not (policy["mnemonicsInSource"] or policy.get("mnemonicGroup")) and (
            plain_ampersands(amp_reference) > plain_ampersands(value)):
        errors.append("утрачен одиночный амперсанд")
    if Counter(ENTITY.findall(source)) - Counter(ENTITY.findall(value)):
        errors.append("утрачена техническая сущность XML")
    if detail.get("presetContext") and preset_placeholder(source, value):
        errors.append("заглушка перевода встроенного шаблона поиска")
    if mnemonic_error(policy, value, previous or None):
        errors.append("утрачена, добавлена или повреждена мнемоника")
    if detail.get("kind") == "MENUITEM":
        suffix = value.partition("\t")[2]
        reference_suffix = (previous or source).partition("\t")[2]
        if suffix != reference_suffix:
            errors.append("изменена служебная подпись горячей клавиши")
    if policy["warnOnLength"] and len(value) > max(28, len(source) * 1.8):
        warnings.append("проверить ширину элемента в интерфейсе")
    return errors, warnings


def mnemonic_conflicts(model):
    groups = {}
    for key, detail in model.origins.items():
        group = detail["checks"].get("mnemonicGroup")
        if group:
            for locale, text in model.entries[key].items():
                for char in set(mnemonic_chars(text.partition("\t")[0])) - {None}:
                    groups.setdefault((group, locale, char), []).append(key)
    return {(group, locale, char, *sorted(keys)) for (group, locale, char), keys in groups.items()
            if len(keys) > 1}


def catalog_format_issues(paths):
    for path in paths:
        catalog = json.loads(path.read_text(encoding="utf-8-sig"))
        for key, entry in catalog.get("strings", catalog.get("seedStrings", {})).items():
            translations = entry.get("translations", {})
            source = translations.get("en-US")
            if not isinstance(source, str):
                continue
            expected = format_signature(source)
            for locale, value in translations.items():
                if isinstance(value, str) and value.strip() and format_signature(value) != expected:
                    yield {"catalog": str(path), "key": key, "locale": locale}


def check_popups(path):
    catalog = json.loads(path.read_text(encoding="utf-8-sig"))
    for key, entry in catalog["strings"].items():
        if entry["kind"] != "POPUP":
            continue
        source = entry["translations"]["en-US"]
        policy = {"mnemonicsInSource": len(mnemonic_chars(source)), "mnemonicGroup": "menu"}
        for locale in catalog["targetLanguages"]:
            value = entry["translations"].get(locale, "")
            if not value or mnemonic_error(policy, value):
                print(f"{key}/{locale}: у пункта меню повреждена обязательная мнемоника.")
                return 1
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--popups":
        sys.exit(check_popups(Path(sys.argv[2])))
    print(json.dumps(list(catalog_format_issues(Path(path) for path in sys.argv[1:])), ensure_ascii=True))
