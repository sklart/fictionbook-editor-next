"""Render the Phase D summary from the measurements of one Optimized build."""

import argparse
import json
from pathlib import Path


TIMINGS = (
    ("Комплексный сценарий", "integrated"),
    ("Открытие", "open_document"),
    ("Первый поиск", "find_first"),
    ("Поиск после правки", "find_after_edit"),
    ("Найти все", "find_all"),
    ("Переход к последнему совпадению", "goto_last_result"),
    ("Первый регулярный поиск", "find_regex"),
    ("Повторный регулярный поиск", "repeat_regex"),
    ("Массовая замена", "replace_all"),
    ("Ввод до обработки сообщений", "type_to_ready"),
    ("Вставка одной строки", "paste"),
    ("Большая вставка", "paste_large"),
    ("Undo", "undo"),
    ("Redo", "redo"),
    ("Шесть команд прокрутки", "scroll"),
    ("Построение дерева", "tree"),
    ("Добавление ветви дерева", "tree_branch_insert"),
    ("Удаление ветви дерева", "tree_branch_remove"),
    ("Проверка орфографии видимой страницы", "spellcheck_page"),
    ("Валидация", "validate"),
    ("Сохранение", "save"),
    ("Автосохранение", "recovery"),
    ("Сумма наблюдаемых ожиданий UI", "ui_observed_wait"),
    ("p95 задержки обработанных сообщений UI", "ui_answered_response_p95"),
    ("Максимум задержки обработанного сообщения UI", "ui_answered_response_max"),
    ("Максимум задержки ответа окна при автосохранении", "recovery_ui_max"),
    ("Тело → Код", "body_source"),
    ("Код → Тело после правки", "source_body_edited"),
    ("Код → Тело без правки", "source_body_unchanged"),
    ("Повторный Тело → Код", "body_source_repeated"),
    ("Скрипт «Общая статистика»", "script_statistics"),
    ("Закрытие", "close"),
)

MEMORY = (
    ("Private Bytes после открытия", "open_document_private_bytes"),
    ("Private Bytes после построения дерева", "tree_private_bytes"),
    ("Private Bytes после первого поиска", "find_first_private_bytes"),
    ("Private Bytes в «Коде»", "body_source_private_bytes"),
    ("Private Bytes после возврата в «Тело»", "source_body_edited_private_bytes"),
    ("Private Bytes после сохранения", "save_private_bytes"),
    ("Private Bytes после автосохранения", "recovery_private_bytes"),
    ("Пиковые Private Bytes сценария", "integrated_peak_private_bytes"),
    ("Пиковый Working Set сценария", "integrated_peak_working_set"),
)


def number(value, decimals):
    return f"{value:,.{decimals}f}".replace(",", " ").replace(".", ",")


def sample(row, build, divisor, decimals):
    stats = row.get(build)
    if not stats or not stats["n"]:
        return "—"
    return f"{number(stats['median'] / divisor, decimals)} ({stats['n']})"


def reduction(row):
    value = row.get("reduction_pct")
    if value is None:
        return "—"
    result = f"{number(value, 2)}%"
    return f"{result} (регрессия)" if value < 0 else result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("measurements", type=Path)
    parser.add_argument("--optimized-sha256", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = json.loads(args.measurements.read_text(encoding="utf-8-sig"))
    runtimes = [environment["runtimeSha256"].get("optimized", {}) for environment in report["environments"]]
    if not runtimes or runtimes[0].get("FBE.exe", "").lower() != args.optimized_sha256.lower():
        parser.error("Measurements do not represent the specified Optimized executable")
    if any(runtime != runtimes[0] for runtime in runtimes):
        parser.error("Measurements represent different Optimized runtime files")
    results = {(row["fixture"], row["metric"]): row for row in report["results"]}
    fixtures = ("text-1mib", "text-5mib", "text-10mib")
    for fixture in fixtures:
        row = results.get((fixture, "workload_integrated_ms"), {})
        if any((row.get(build) or {}).get("n", 0) < 5 for build in ("baseline", "optimized")):
            parser.error(f"The integrated comparison for {fixture} needs five completed samples per build")

    lines = [
        "# Итоговый комплексный сценарий Phase D", "",
        f"SHA-256 Optimized FBE.exe — `{args.optimized_sha256.lower()}`.",
    ]
    if main_js_sha := runtimes[0].get("main.js"):
        lines.append(f"SHA-256 загрузчика `main.js` — `{main_js_sha.lower()}`.")
    if statistics_sha := runtimes[0].get("general-statistics.js"):
        lines.append(f"SHA-256 скрипта «Общая статистика» — `{statistics_sha.lower()}`.")
    lines += [
        "",
        "В скобках указано число замеров. Положительное сокращение означает ускорение. "
        "Для UI приведена сумма наблюдаемых задержек ответов, включая ожидания до лимита опроса.", "",
        "| Размер | Операция | Baseline, мс | Optimized, мс | Сокращение | Ускорение, раз |",
        "|---|---|---:|---:|---:|---:|",
    ]
    for fixture, size in zip(fixtures, (1, 5, 10)):
        for title, metric in TIMINGS:
            row = results.get((fixture, f"workload_{metric}_ms"), {})
            factor = row.get("speedup")
            speed = number(factor, 2) if factor is not None else "—"
            lines.append(f"| {size} МиБ | {title} | {sample(row, 'baseline', 1, 3)} | "
                         f"{sample(row, 'optimized', 1, 3)} | {reduction(row)} | {speed} |")
    lines += [
        "", "## Память", "",
        "| Размер | Показатель | Baseline, МиБ | Optimized, МиБ | Снижение |",
        "|---|---|---:|---:|---:|",
    ]
    for fixture, size in zip(fixtures, (1, 5, 10)):
        for title, metric in MEMORY:
            row = results.get((fixture, f"workload_{metric}"), {})
            lines.append(f"| {size} МиБ | {title} | {sample(row, 'baseline', 2**20, 2)} | "
                         f"{sample(row, 'optimized', 2**20, 2)} | {reduction(row)} |")
    args.output.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
