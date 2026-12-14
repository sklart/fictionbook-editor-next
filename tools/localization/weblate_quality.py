"""Проверки изменённых переводов по формату и ресурсу."""
from collections import Counter
import re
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
MOJIBAKE = re.compile(r"(?:[ÐÑ][\u0080-\u00bf]){2,}|(?:[РС][\u0400-\u045f\u00a0-\u00bf]){4,}|Ã[\u0080-\u00bf]|â[€\u0080-\u00bf]")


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


def checks(spec, key, detail, source):
    kind = detail.get("kind")
    if kind in {"POPUP", "MENUITEM"} or kind in {"CAPTION", "TEXT", "CONTROL"}:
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
    return Counter(token for token in NSIS.findall(value) if token not in ('$\\\"', "$\\'", "$$"))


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
    if any(unicodedata.category(char) == "Cc" and char not in "\r\n\t" for char in value):
        errors.append("недопустимый управляющий символ")
    if "\ufffd" in value or MOJIBAKE.search(value):
        errors.append("признаки повреждённой кодировки")
    if policy["format"] == "nsis":
        if not nsis_safe(value):
            errors.append("недопустимое экранирование NSIS")
        # Управляющие последовательности могут отличаться в имеющейся локали.
        reference = previous if previous and (previous_source is None or previous_source == source) else source
        if nsis_signature(value) != nsis_signature(reference):
            errors.append("изменены переменные или управляющие последовательности NSIS")
    else:
        if format_signature(source) != format_signature(value):
            errors.append("изменены тип, количество, формат или порядок аргументов")
        if detail.get("catalog", "").endswith(("/app-ui/catalog.json", "/plugin-ui/catalog.json")):
            # В генераторе RC2 существующие escape-последовательности сохраняются.
            # Запрещаем обратный слеш у границы литерала и перед экранированной кавычкой.
            if re.search(r'\\(?:["\r\n]|$)', value):
                errors.append("недопустимая обратная косая черта в литерале RC2")
    if Counter(TAG.findall(value)) != Counter(TAG.findall(source)):
        errors.append("изменены технические теги или атрибуты")
    if ENCODED_TAG.search(value) and not ENCODED_TAG.search(source):
        errors.append("добавлена закодированная разметка")
    expected = policy["mnemonicsInSource"]
    if expected or policy.get("mnemonicGroup"):
        actual = mnemonic_chars(value.partition("\t")[0])
        if None in actual or (expected and len(actual) < expected):
            errors.append("утрачена или повреждена мнемоника")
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
