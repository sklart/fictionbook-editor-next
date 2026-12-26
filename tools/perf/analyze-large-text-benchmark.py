"""Summarize Phase D full-process benchmarks and preserve failed samples."""

import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
import re
from statistics import median, quantiles


EVENT = re.compile(r"; seq=(\d+); elapsed=(\d+);.*; code=(\w+);")
SCRIPT_ERROR = re.compile(
    r"; seq=(\d+); elapsed=(\d+);.*; category=script; code=J900; "
    r"message=level=error; failed-stage=(J\d{3});(.*)"
)
SOURCE_MEMORY_EVENT = re.compile(
    r"; seq=(\d+); elapsed=(\d+);.*; category=source-memory; code=(SM1\d\d); "
    r"message=source-private-bytes=(\d+); source-working-set-bytes=(\d+); source-committed-bytes=(\d+); "
    r"source-reserved-bytes=(\d+); source-largest-free-region-bytes=(\d+)"
)
SOURCE_MEMORY_STAGES = {
    "SM100": "before_source_parse",
    "SM101": "after_source_parse",
    "SM103": "after_source_input_release",
    "SM102": "after_body_apply_attempt",
    "SM110": "before_xslt_output",
    "SM111": "before_html_assignment",
    "SM112": "after_html_assignment",
    "SM120": "before_utf8_transfer",
    "SM121": "after_utf8_transfer",
}
SOURCE_MEMORY_COLUMNS = (
    "run", "fixture", "fixtureSha256", "build", "repeat", "warmup", "status",
    "seq", "elapsedMs", "operation", "stage", "privateBytes", "workingSetBytes",
    "committedBytes", "reservedBytes", "largestFreeRegionBytes",
)
INTERVALS = {
    "open_document_ms": ("D110", "D113"),
    "ready_frame_ms": ("D110", "S230"),
    "read_and_parse_ms": ("J112", "J113"),
    "body_xslt_ms": ("J581", "J582"),
    "body_html_prepare_ms": ("J582", "J590"),
    "body_dom_and_restore_ms": ("J590", "J595"),
    "body_inner_html_ms": ("J590", "J591"),
    "body_restore_spaces_ms": ("J591", "J595"),
    "inflate_and_preview_ms": ("J595", "J597"),
    "inflate_paragraphs_ms": ("J595", "J596"),
    "attach_document_ms": ("M130", "M140"),
    "initialize_tree_window_ms": ("M140", "M150"),
    "initialize_extensions_ms": ("M150", "M160"),
}
OPERATIONS = {
    "Открытие": "open_document_ms",
    "Открытие в комплексном сценарии": "workload_open_document_ms",
    "Первый ответ главного окна": "open_to_first_response_ms",
    "Ввод одного символа": "workload_type_ms",
    "Обработка сообщений после ввода": "workload_type_ready_ms",
    "Ввод и обработка сообщений": "workload_type_to_ready_ms",
    "Вставка": "workload_paste_ms",
    "Вставка 2 048 строк": "workload_paste_large_ms",
    "Undo": "workload_undo_ms",
    "Redo": "workload_redo_ms",
    "Первый поиск": "workload_find_first_ms",
    "Первичное построение поискового снимка": "workload_initial_search_snapshot_ms",
    "Поиск после правки": "workload_find_after_edit_ms",
    "Регулярный поиск": "workload_find_regex_ms",
    "Повторный регулярный поиск": "workload_repeat_regex_ms",
    "Найти все": "workload_find_all_ms",
    "Переход к последнему совпадению": "workload_goto_last_result_ms",
    "Заменить все": "workload_replace_all_ms",
    "Построение дерева": "workload_tree_ms",
    "Обновление дерева после вставки раздела": "workload_tree_branch_insert_ms",
    "Обновление дерева после удаления раздела": "workload_tree_branch_remove_ms",
    "Прокрутка": "workload_scroll_ms",
    "Орфография на странице": "workload_spellcheck_page_ms",
    "Валидация": "workload_validate_ms",
    "Сохранение": "workload_save_ms",
    "XSD-валидация при сохранении": "workload_save_xsd_ms",
    "Запись временного FB2": "workload_save_serialize_ms",
    "Нормализация ссылок при сохранении": "workload_save_normalize_links_ms",
    "Закрытие нативной операции Undo при нормализации": "workload_save_close_native_undo_ms",
    "Recovery": "workload_recovery_ms",
    "Наибольшая задержка UI при recovery": "workload_recovery_ui_max_ms",
    "Наибольшая длительность попытки замера UI при тайм-ауте recovery": "workload_recovery_ui_probe_attempt_max_ms",
    "Тело → Код": "workload_body_source_ms",
    "Код → Тело после правки": "workload_source_body_edited_ms",
    "Код → Тело без правки": "workload_source_body_unchanged_ms",
    "Повторное переключение Тело → Код": "workload_body_source_repeated_ms",
    "Комплектный скрипт «Общая статистика»": "workload_script_statistics_ms",
    "Закрытие редактора после открытия": "close_ms",
    "Закрытие редактора после редактирования": "workload_close_ms",
    "Комплексный сценарий": "workload_integrated_ms",
    "Комплексный сценарий · Сумма наблюдаемых задержек UI ≥50 мс": "workload_ui_observed_wait_ms",
    "Комплексный сценарий · p95 ответа UI": "workload_ui_response_p95_ms",
    "Комплексный сценарий · p95 полученных ответов UI": "workload_ui_answered_response_p95_ms",
    "Комплексный сценарий · максимум полученных ответов UI": "workload_ui_answered_response_max_ms",
    "Комплексный сценарий · самый длительный запрос без ответа": "workload_ui_unanswered_attempt_max_ms",
}
MEMORY = {
    "После первого ответа окна · Private Bytes": "open_private_bytes",
    "После открытия в комплексном сценарии · Private Bytes": "workload_open_document_private_bytes",
    "После паузы idle · Private Bytes": "open_stable_private_bytes",
    "После первого ответа окна · Working Set": "open_working_set_bytes",
    "После открытия в комплексном сценарии · Working Set": "workload_open_document_working_set",
    "После первого ответа окна · Virtual Size": "open_virtual_bytes",
    "После паузы idle · Свободное адресное пространство": "open_stable_free_address_bytes",
    "После паузы idle · Наибольший непрерывный свободный диапазон": "open_stable_largest_free_region_bytes",
    "После построения дерева · Private Bytes": "workload_tree_private_bytes",
    "После поиска · Private Bytes": "workload_find_after_edit_private_bytes",
    "В представлении «Код» · Private Bytes": "workload_body_source_private_bytes",
    "После возврата в «Тело» · Private Bytes": "workload_source_body_edited_private_bytes",
    "После сохранения · Private Bytes": "workload_save_private_bytes",
    "После recovery · Private Bytes": "workload_recovery_private_bytes",
    "Открытие · Peak Private Bytes": "open_peak_private_bytes",
    "Открытие · Peak Working Set": "open_peak_working_set_bytes",
    "Пик к моменту открытия в комплексном сценарии · Private Bytes": "workload_open_document_peak_private_bytes",
    "Пик к моменту открытия в комплексном сценарии · Working Set": "workload_open_document_peak_working_set",
    "Комплексный сценарий · Peak Private Bytes": "workload_integrated_peak_private_bytes",
    "Комплексный сценарий · Peak Working Set": "workload_integrated_peak_working_set",
}


def read_trace(folder):
    events = {}
    matches = []
    for log in folder.glob("fbe-trace-*.log"):
        matches.extend(EVENT.findall(log.read_text(encoding="utf-8-sig", errors="replace")))
    for _, elapsed, code in sorted(matches, key=lambda row: int(row[0])):
        if "D110" in events and code in {"D110", "D111", "D112", "D114", "J900"}:
            break
        events.setdefault(code, int(elapsed))
    return {
        metric: events[last] - events[first]
        for metric, (first, last) in INTERVALS.items()
        if first in events and last in events and events[last] >= events[first]
    }


def read_transition(report):
    with report.open(encoding="utf-8", newline="") as source:
        rows = list(csv.DictReader(source, delimiter="\t"))
    first, _, *repeated = rows
    values = {
        "first_body_source_ms": float(first["body_source_ms"]),
        "first_source_body_ms": float(first["source_body_ms"]),
        "first_transition_heartbeat_max_ms": float(first["heartbeat_max_ms"]),
        "repeated_body_source_ms": median(float(row["body_source_ms"]) for row in repeated),
        "repeated_source_body_ms": median(float(row["source_body_ms"]) for row in repeated),
        "repeated_transition_heartbeat_max_ms": max(float(row["heartbeat_max_ms"]) for row in repeated),
        "transition_heartbeat_timeouts": sum(int(row["heartbeat_timeouts"]) for row in rows),
    }
    for metric in ("private_bytes", "peak_private_bytes", "index_live_delta", "index_ms", "map_body_ms", "map_source_ms"):
        values[metric] = median(float(row[metric]) for row in repeated)
    return values


def read_last_script_error(folder):
    latest = None
    for log in folder.glob("fbe-trace-*.log"):
        with log.open(encoding="utf-8-sig", errors="replace") as source:
            for line in source:
                match = SCRIPT_ERROR.search(line)
                if not match:
                    continue
                seq, elapsed, stage, metadata = match.groups()
                order = int(elapsed), int(seq)
                if latest is not None and order <= latest[0]:
                    continue
                diagnostic = {"stage": stage, "elapsedMs": order[0]}
                for key in ("number", "line"):
                    value = re.search(fr"; {key}=(-?\d+)(?:;|$)", ";" + metadata)
                    if value:
                        diagnostic[key] = int(value[1])
                latest = order, diagnostic
    return latest[1] if latest is not None else None


def read_source_memory(folder):
    samples = []
    for log in folder.glob("fbe-trace-*.log"):
        with log.open(encoding="utf-8-sig", errors="replace") as source:
            for line in source:
                match = SOURCE_MEMORY_EVENT.search(line)
                if match and match[3] in SOURCE_MEMORY_STAGES:
                    seq, elapsed, code, *counters = match.groups()
                    samples.append((int(seq), int(elapsed), code, counters))
    applying_source = False
    for seq, elapsed, code, counters in sorted(samples):
        if code == "SM100":
            applying_source = True
        if code in {"SM120", "SM121"}:
            operation = "body_to_source"
        else:
            operation = "source_to_body_edited" if applying_source else "open_document"
        yield dict(seq=seq, elapsedMs=elapsed, operation=operation, stage=SOURCE_MEMORY_STAGES[code],
                   **dict(zip(SOURCE_MEMORY_COLUMNS[-5:], map(int, counters))))
        if code == "SM102":
            applying_source = False


def read_save_phases(folder):
    events = []
    structure_events = []
    for log in folder.glob("fbe-trace-*.log"):
        with log.open(encoding="utf-8-sig", errors="replace") as source:
            for line in source:
                if "; category=normalization; code=N13" in line or "; category=normalization; code=N117;" in line:
                    match = EVENT.search(line)
                    if match:
                        structure_events.append((int(match[2]), match[3]))
                    continue
                if "; category=document; code=D21" not in line:
                    continue
                match = EVENT.search(line)
                if match and match[3] in {"D212", "D213", "D214", "D215"}:
                    duration = re.search(r"; duration-us=(\d+)(?:;|$)", line)
                    events.append((int(match[1]), int(match[2]), match[3], int(duration[1]) if duration else None))
    order = [code for _, _, code, _ in sorted(events)]
    values = {}
    if len({code for _, code in structure_events}) == len(structure_events):
        timestamps = {code: elapsed for elapsed, code in structure_events}
        structure_phases = ("titles", "relocate", "remove_empty", "pack_text",
                            "relocate_after_changes", "split_breaks", "remove_empty_after_changes")
        phases = [(f"workload_save_structure_{name}_ms", f"N{phase}", f"N{phase + 1}")
                  for phase, name in enumerate(structure_phases, 130)]
        phases += [("workload_save_normalize_links_ms", "N117", "N138"),
                   ("workload_save_close_native_undo_ms", "N138", "N139")]
        for metric, first_code, last_code in phases:
            first = timestamps.get(first_code)
            last = timestamps.get(last_code)
            if first is not None and last is not None and last > first:
                values[metric] = last - first
    if len(set(order)) != len(order):
        return order, values
    elapsed = {code: time for _, time, code, _ in events}
    precise = {code: duration for _, _, code, duration in events if duration is not None}
    for metric, first, last in (
        ("workload_save_xsd_ms", "D212", "D213"),
        ("workload_save_serialize_ms", "D214", "D215"),
    ):
        if first in elapsed and last in elapsed:
            if precise.get(last, 0) > 0:
                values[metric] = precise[last] / 1000
            elif elapsed[last] > elapsed[first]:
                values[metric] = elapsed[last] - elapsed[first]
    return order, values


def read_paste_phases(folder):
    events = []
    for path in folder.glob("fbe-trace-*.log"):
        with path.open(encoding="utf-8-sig", errors="replace") as source:
            for line in source:
                if "; category=clipboard; code=CP33" in line and (match := EVENT.search(line)):
                    events.append((int(match[1]), int(match[2]), match[3]))
    events.sort()
    values = {}
    expected = [f"CP{code}" for code in range(330, 336)]
    names = ("prepare", "insert", "finish_insertion", "normalize", "close_undo")
    for index, paste in enumerate(("paste", "paste_large")):
        group = events[index * len(expected):(index + 1) * len(expected)]
        if [code for _, _, code in group] != expected:
            break
        for (_, start, _), (_, end, _), name in zip(group, group[1:], names):
            if end > start:
                values[f"workload_{paste}_{name}_ms"] = end - start
    return values


def read_workload(report):
    values = {}
    boundaries = {}
    with report.open(encoding="utf-8-sig", newline="") as source:
        for row in csv.DictReader(source, delimiter="\t"):
            if row["operation"] == "BEGIN":
                continue
            if row["operation"].endswith("_qpc"):
                boundaries[row["operation"]] = float(row["ms"])
                continue
            if row["operation"] == "ERROR":
                failed = f'workload_{row["ms"]}_'
                values = {key: value for key, value in values.items() if not key.startswith(failed)}
                continue
            if None in row or any(value is None for value in row.values()):
                break
            for metric, value in row.items():
                if metric != "operation":
                    operation = row["operation"]
                    unit = "count" if metric == "ms" and operation.endswith(("_builds", "_timeouts", "_verified")) else metric
                    values[f"workload_{operation}_{unit}"] = float(value)
    if values.get("workload_recovery_ui_timeouts_count", 0):
        duration = values.pop("workload_recovery_ui_max_ms", None)
        if duration is not None:
            values["workload_recovery_ui_probe_attempt_max_ms"] = duration
    if {"workload_type_ms", "workload_type_ready_ms"} <= values.keys():
        values["workload_type_to_ready_ms"] = values["workload_type_ms"] + values["workload_type_ready_ms"]
    ui = report.with_name("ui-latencies.tsv")
    if ui.is_file() and {"integrated_begin_qpc", "close_requested_qpc"} <= boundaries.keys():
        values.update(read_ui_latencies(ui, boundaries["integrated_begin_qpc"], boundaries["close_requested_qpc"]))
    return values


def has_statistics_error(folder):
    report = folder / "statistics.txt"
    if not report.is_file():
        return False
    with report.open(encoding="utf-8-sig") as source:
        return re.match(r"Error at line \d+:", source.readline()) is not None


def read_ui_latencies(report, begin, end):
    responses = []
    observed_delays = []
    unanswered = []
    with report.open(encoding="utf-8-sig", newline="") as source:
        for row in csv.DictReader(source, delimiter="\t"):
            started = float(row["qpc_ms"])
            duration = float(row["duration_ms"])
            if not (begin <= started and started + duration <= end):
                continue
            if row["responded"] == "True":
                responses.append(duration)
            else:
                unanswered.append(duration)
            if duration >= 50:
                observed_delays.append(duration)
    if not responses and not unanswered:
        return {}
    values = {
        "workload_ui_observed_wait_ms": sum(observed_delays),
        "workload_ui_delayed_messages_count": len(observed_delays),
        "workload_ui_unanswered_messages_count": len(unanswered),
    }
    if unanswered:
        values["workload_ui_unanswered_attempt_max_ms"] = max(unanswered)
    response_metric = "workload_ui_answered_response" if unanswered else "workload_ui_response"
    if responses:
        values[f"{response_metric}_max_ms"] = max(responses)
    if len(responses) >= 5:
        values[f"{response_metric}_p95_ms"] = quantiles(responses, n=20, method="inclusive")[-1]
    return values


def statistics(values):
    return {
        "n": len(values),
        "median": median(values),
        "min": min(values),
        "max": max(values),
        "p95": quantiles(values, n=20, method="inclusive")[-1] if len(values) >= 5 else None,
    }


def write_acceptance(path, results, failures, labels, fixtures):
    by_fixture = {(row["fixture"], row["metric"]): row for row in results}
    failure_counts = defaultdict(int)
    for failure in failures:
        failure_counts[failure["fixture"], failure.get("build", "baseline")] += 1

    def fixture_size(fixture):
        match = re.fullmatch(r"text-(\d+)mib(?:-.+)?", fixture)
        return int(match[1]) if match else float("inf")

    standard_fixtures = {f"text-{size}mib" for size in (1, 5, 10, 25, 50, 100)}
    report_fixtures = set(fixtures)
    if not report_fixtures or report_fixtures & standard_fixtures:
        report_fixtures.update(standard_fixtures)
    fixture_rows = [
        (fixture, f"{fixture_size(fixture)} МиБ" if fixture in standard_fixtures else fixture)
        for fixture in sorted(report_fixtures, key=lambda fixture: (fixture_size(fixture), fixture))
    ]

    def availability(row, fixture):
        if row.get("baseline") and row.get("optimized"):
            return "непарные замеры" if not row["paired"] else "нулевой Baseline"
        if row.get("baseline") or row.get("optimized"):
            build = "baseline" if row.get("baseline") else "optimized"
            return f"только {labels[build]}"
        if any(failure_counts[fixture, build] for build in labels):
            return "замера нет, см. сбои"
        return "не измерено"

    lines = ["# Phase D — таблицы по размерам", "",
             "Медиана и число отдельных процессов указаны вместе. Сокращение времени или памяти положительно при улучшении.",
             "Открытие и его пик берутся из отдельного теста открытия, если он дал парный результат. "
             "В остальных случаях указан парный результат открытия в сценарии редактирования с пометкой ¹.",
             "Список сбоев и размеры выборок находятся в measurements.json.", "",
             "| Размер | Открытие | Поиск после правки | Сохранение | Тело → Код | Код → Тело с правкой | Пиковые Private Bytes при открытии | Комплексный сценарий |",
             "|---|---:|---:|---:|---:|---:|---:|---:|"]
    overview = (
        ("open_document_ms", "workload_open_document_ms"), ("workload_find_after_edit_ms",),
        ("workload_save_ms",), ("workload_body_source_ms",), ("workload_source_body_edited_ms",),
        ("open_peak_private_bytes", "workload_open_document_peak_private_bytes"), ("workload_integrated_ms",),
    )
    for fixture, fixture_label in fixture_rows:
        columns = [fixture_label]
        for metrics in overview:
            rows = [by_fixture.get((fixture, metric), {}) for metric in metrics]
            for index, row in enumerate(rows):
                delta = row.get("reduction_pct")
                if delta is not None:
                    columns.append(f"{delta:+.2f}%" + ("¹" if index else ""))
                    break
            else:
                columns.append(availability(next((row for row in rows if row), {}), fixture))
        lines.append("| " + " | ".join(columns) + " |")
    lines.append("")
    for fixture, fixture_label in fixture_rows:
        lines += [f"## {fixture_label}", ""]
        for mapping, title, scale in ((OPERATIONS, "Время (мс)", 1), (MEMORY, "Память (МиБ)", 1 / 1024**2)):
            lines += [title, "", f"| Показатель | {labels['baseline']} (n) | {labels['optimized']} (n) | Сокращение | × |",
                      "|---|---:|---:|---:|---:|"]
            for label, metric in mapping.items():
                row = by_fixture.get((fixture, metric), {})
                columns = [label]
                for build in ("baseline", "optimized"):
                    sample = row.get(build)
                    columns.append(f'{sample["median"] * scale:.2f} ({sample["n"]})' if sample else "—")
                delta = row.get("reduction_pct")
                columns.append(f"{delta:+.2f}%" + (" (рост)" if delta < 0 else "")
                               if delta is not None else availability(row, fixture))
                ratio = row.get("speedup")
                columns.append(f"{ratio:.2f}" if ratio is not None else "—")
                lines.append("| " + " | ".join(columns) + " |")
            lines.append("")
        problem_count = sum(row["fixture"] == fixture for row in failures)
        if problem_count:
            lines.extend((f"Сбои и тайм-ауты в этом размере — {problem_count}.", ""))
    path.write_text("\n".join(lines), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--fixture", action="append", help="Summarize only the named fixture (repeatable)")
    parser.add_argument("--baseline-label", help="Display name for the first runtime")
    parser.add_argument("--optimized-label", help="Display name for the second runtime")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    groups = defaultdict(list)
    source_digests = defaultdict(set)
    fixture_checksums = {}
    metric_runtimes = {}
    source_memory = []
    failures = []
    completion = defaultdict(Counter)
    provenance = []
    for run_index, directory in enumerate(args.runs):
        environment = json.loads((directory / "environment.json").read_text(encoding="utf-8-sig"))
        acceptance_roundtrip = environment.get("acceptanceRoundtrip", False)
        if provenance and acceptance_roundtrip != provenance[0].get("acceptanceRoundtrip", False):
            parser.error("Summarize acceptance roundtrips separately from other workloads")
        for field in ("cpu", "logicalCpus", "os", "powerPlan"):
            if provenance and environment.get(field) != provenance[0].get(field):
                parser.error(f"Different benchmark {field} in {directory}. Use separate reports.")
        compare_fast_modes = environment.get("compareFastModes", False)
        if compare_fast_modes:
            hashes = environment.get("runtimeSha256", {})
            if not hashes.get("baseline") or hashes["baseline"] != hashes.get("optimized"):
                parser.error("Normal and Fast Mode must use the same executable and runtime")
        provenance.append(dict(directory=str(directory), **environment))
        for status_path in sorted(directory.glob("*/*/status.json")):
            if args.fixture and status_path.parent.parent.name not in args.fixture:
                continue
            status = json.loads(status_path.read_text(encoding="utf-8-sig"))
            fixture, checksum = status["fixture"], status["sha256"]
            if fixture_checksums.setdefault(fixture, checksum) != checksum:
                parser.error(f"Different test books use the same fixture name: {status_path}")
            build = status.get("build", "baseline")
            statistics_error = environment.get("scenario") == "workload" and has_statistics_error(status_path.parent)
            if statistics_error and status["status"] == "PASS":
                parser.error(f"A completed workload contains a statistics script error: {status_path}")
            completion[run_index, fixture, build, status["warmup"]][status["status"]] += 1
            if compare_fast_modes and status.get("fastMode") != (build == "optimized"):
                parser.error(f"Incorrect Fast Mode assignment in {status_path}")
            if environment.get("traceWorkloadPhases"):
                details = {key: status[key] for key in ("fixture", "repeat", "warmup", "status")}
                source_memory.extend(dict(run=str(directory), fixtureSha256=status["sha256"],
                                          build=status.get("build", "baseline"), **details, **sample)
                                     for sample in read_source_memory(status_path.parent))
            compare_source_blocks = environment.get("compareSourceBlockModes", False)
            digest = status.get("sourceSha256", "") if compare_source_blocks else ""
            if compare_source_blocks:
                if (status["status"] == "PASS" or digest) and not re.fullmatch(r"[0-9a-f]{64}", digest):
                    parser.error(f"Missing or invalid Source SHA-256 in {status_path}")
                if digest:
                    source_digests[(status["fixture"], status["sha256"])].add(digest)
            workload = status_path.parent / "workload.tsv"
            if status["status"] != "PASS":
                failure = dict(status, evidence=str(status_path))
                if "failedOperation" not in failure and workload.is_file():
                    for line in reversed(workload.read_text(encoding="utf-8-sig", errors="replace").splitlines()):
                        fields = line.split("\t", maxsplit=2)
                        if len(fields) == 3 and fields[0] == "ERROR":
                            failure.update(failedOperation=fields[1], runtimeError=fields[2])
                            break
                diagnostic = read_last_script_error(status_path.parent)
                if diagnostic:
                    failure["lastScriptError"] = diagnostic
                if statistics_error:
                    failure["scriptStatisticsError"] = True
                prompt_path = status_path.parent / "slow-script-prompt.json"
                if prompt_path.is_file():
                    try:
                        prompt = json.loads(prompt_path.read_text(encoding="utf-8-sig"))
                    except (ValueError, OSError) as error:
                        parser.error(f"Cannot read dialog evidence {prompt_path}: {error}")
                    if not isinstance(prompt, dict) or prompt.get("kind") != "mshtml-slow-script-dialog":
                        parser.error(f"Invalid dialog evidence: {prompt_path}")
                    failure["observedDialog"] = dict(prompt, evidence=str(prompt_path))
                failures.append(failure)
            if environment.get("scenario") == "workload":
                values = read_workload(workload) if workload.is_file() else {}
                if statistics_error:
                    values = {key: value for key, value in values.items()
                              if not key.startswith("workload_script_statistics_")}
                if not acceptance_roundtrip and environment.get("traceWorkloadPhases") and environment.get("largePasteLines"):
                    values.update(read_paste_phases(status_path.parent))
                if environment.get("roundtripOnly"):
                    order, save_phases = read_save_phases(status_path.parent)
                    values.update(save_phases)
                    if environment.get("compareSaveValidationModes") and status["status"] == "PASS":
                        expected = ["D214", "D215", "D212", "D213"] if build == "optimized" else ["D212", "D213", "D214", "D215"]
                        if order != expected:
                            parser.error(f"Save validation did not use its assigned mode in {status_path}")
                if compare_source_blocks and not digest:
                    values = {key: value for key, value in values.items()
                              if not key.startswith(("workload_body_source_", "workload_source_body_"))}
            else:
                values = read_trace(status_path.parent)
            opening = status_path.parent / "open.json"
            if status["status"] == "PASS" and opening.is_file():
                values.update(json.loads(opening.read_text(encoding="utf-8-sig")))
            report = status_path.parent / "transition.tsv"
            if status["status"] == "PASS" and report.is_file():
                values.update(read_transition(report))
            if not status["warmup"]:
                for metric, value in values.items():
                    key = status["fixture"], status["sha256"], metric, status.get("build", "baseline")
                    runtime = environment.get("runtimeSha256", {}).get(build)
                    if runtime:
                        old_runtime = metric_runtimes.setdefault(key, runtime)
                        if old_runtime != runtime:
                            parser.error(f"Different {build} runtimes measured {metric} for {fixture}. Use separate reports.")
                    groups[key].append(((run_index, status["repeat"]), value))

    if len({environment.get("fastMode", False) for environment in provenance}) > 1:
        parser.error("Summarize normal and Fast Mode runs separately")
    mode_comparisons = {environment.get("compareFastModes", False) for environment in provenance}
    if len(mode_comparisons) > 1:
        parser.error("Summarize the same-build Normal vs. Fast Mode comparison separately")
    if True in mode_comparisons and len({
        tuple(sorted(environment["runtimeSha256"]["baseline"].items())) for environment in provenance
    }) > 1:
        parser.error("Summarize Fast Mode comparisons with different runtime hashes separately")
    labels = {"baseline": "Обычный режим", "optimized": "Fast Mode"} if True in mode_comparisons else {
        "baseline": "Baseline", "optimized": "Optimized"
    }
    if all(set(environment.get("runtimeSha256", {})) == {"baseline"} for environment in provenance):
        labels = {"baseline": "Измеряемая сборка", "optimized": "Вторая сборка"}
    for build, label in (("baseline", args.baseline_label), ("optimized", args.optimized_label)):
        if label is not None:
            if not label.strip() or any(char in label for char in "\r\n|"):
                parser.error(f"Invalid label for {build}")
            labels[build] = label.strip()
    if len({environment.get("compareRecoveryModes", False) for environment in provenance}) > 1:
        parser.error("Summarize the same-build recovery comparison separately from version comparisons")
    if len({environment.get("recoveryOnly", False) for environment in provenance}) > 1:
        parser.error("Summarize standalone recovery separately from the full editing workload")
    if len({environment.get("roundtripOnly", False) for environment in provenance}) > 1:
        parser.error("Summarize the open-and-save workload separately from the full editing workload")
    if len({environment.get("compareSaveValidationModes", False) for environment in provenance}) > 1:
        parser.error("Summarize the same-build save validation comparison separately")
    if len({environment.get("sourceTransitionsOnly", False) for environment in provenance}) > 1:
        parser.error("Summarize standalone Body/Source transitions separately from the full editing workload")
    if len({environment.get("pasteOnly", False) for environment in provenance}) > 1:
        parser.error("Summarize standalone paste separately from the full editing workload")
    edits = {environment.get("sourceEdit") or "xml-declaration-whitespace" for environment in provenance
             if environment.get("scenario") == "workload" and not environment.get("roundtripOnly")
             and not environment.get("searchSnapshotOnly")}
    if len(edits) > 1:
        parser.error("Summarize different Source editing actions separately")
    # Older acceptance reports retain the full-workload tree and paste flags.
    tree_edits = {environment.get("treeBranchEdit", False) for environment in provenance
                  if environment.get("scenario") == "workload" and not environment.get("roundtripOnly")
                  and not environment.get("acceptanceRoundtrip")
                  and not environment.get("sourceTransitionsOnly") and not environment.get("searchSnapshotOnly")}
    if len(tree_edits) > 1:
        parser.error("Summarize workloads with and without structural tree edits separately")
    paste_sizes = {environment.get("largePasteLines", 0) for environment in provenance
                   if environment.get("scenario") == "workload" and not environment.get("roundtripOnly")
                   and not environment.get("acceptanceRoundtrip")
                   and not environment.get("sourceTransitionsOnly") and not environment.get("searchSnapshotOnly")}
    if len(paste_sizes) > 1:
        parser.error("Summarize workloads with different paste sizes separately")
    if len({environment.get("stageSourceBody", False) for environment in provenance}) > 1:
        parser.error("Summarize staged Body probes separately")
    if len({environment.get("searchSnapshotOnly", False) for environment in provenance}) > 1:
        parser.error("Summarize standalone search snapshot construction separately from the full editing workload")
    if len({environment.get("compareSourceBlockModes", False) for environment in provenance}) > 1:
        parser.error("Summarize the same-build UTF-8 transfer comparison separately from version comparisons")
    if any(len(digests) != 1 for digests in source_digests.values()):
        parser.error("The UTF-8 bytes in Source differ between runs for an identical fixture")
    if len({environment.get("compareNormalizationModes", False) for environment in provenance}) > 1:
        parser.error("Summarize the same-build normalization comparison separately from version comparisons")
    if len({environment.get("verifyNormalizationRollback", False) for environment in provenance}) > 1:
        parser.error("Summarize rollback probes separately from regular saves")
    if len({environment.get("traceWorkloadPhases", False) for environment in provenance}) > 1:
        parser.error("Summarize workload phase probes separately from regular timings")

    results = []
    for fixture, checksum, metric in sorted({key[:3] for key in groups}):
        row = dict(fixture=fixture, fixture_sha256=checksum, metric=metric)
        samples_by_repeat = {}
        for build in ("baseline", "optimized"):
            samples = groups.get((fixture, checksum, metric, build), [])
            row[build] = statistics([value for _, value in samples]) if samples else None
            samples_by_repeat[build] = dict(samples)
        baseline_repeats = samples_by_repeat["baseline"]
        optimized_repeats = samples_by_repeat["optimized"]
        paired = bool(baseline_repeats) and baseline_repeats.keys() == optimized_repeats.keys()
        row["paired"] = paired
        before = row["baseline"]["median"] if paired else None
        after = row["optimized"]["median"] if paired else None
        row["reduction_pct"] = 100 * (before - after) / before if before and after is not None else None
        row["speedup"] = before / after if before and after and metric.endswith("_ms") else None
        if paired:
            directions = {"lower": 0, "same": 0, "higher": 0}
            for repeat, baseline_value in baseline_repeats.items():
                optimized_value = optimized_repeats[repeat]
                direction = "same"
                if optimized_value < baseline_value:
                    direction = "lower"
                elif optimized_value > baseline_value:
                    direction = "higher"
                directions[direction] += 1
            row["paired_directions"] = directions
        results.append(row)

    trials = []
    for run_index, environment in enumerate(provenance):
        for fixture in environment.get("fixtures", []):
            if args.fixture and fixture not in args.fixture:
                continue
            for build in environment.get("runtimeSha256", {}):
                recorded = {}
                for warmup, phase, expected in (
                    (True, "warmups", environment["warmups"]),
                    (False, "measured", environment["repeats"]),
                ):
                    observed = completion[run_index, fixture, build, warmup]
                    missing = expected - sum(observed.values())
                    if missing < 0:
                        parser.error(f"More {phase} than planned for {fixture} in {environment['directory']}")
                    recorded[phase] = dict(expected=expected, missing=missing, statuses=dict(observed))
                trials.append(dict(run=environment["directory"], fixture=fixture, build=build, **recorded))
    (args.output / "measurements.json").write_text(
        json.dumps(dict(results=results, failures=failures, environments=provenance, fixtureFilter=args.fixture,
                        variantLabels=labels,
                        trialCompletion=trials,
                        sourceMemorySamples=source_memory),
                   ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    with (args.output / "source-memory.tsv").open("w", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, SOURCE_MEMORY_COLUMNS, delimiter="\t")
        writer.writeheader()
        writer.writerows(source_memory)
    lines = ["# Phase D — измерения", "", "Значения в мс, байтах или событиях согласно имени метрики.", "",
             f"| FB2 | Метрика | {labels['baseline']}, медиана (n) | {labels['optimized']}, медиана (n) | Сокращение | × |",
             "|---|---|---:|---:|---:|---:|"]
    for row in results:
        columns = [row["fixture"], row["metric"]]
        for build in ("baseline", "optimized"):
            sample = row[build]
            columns.append(f'{sample["median"]:.3f} ({sample["n"]})' if sample else "—")
        delta = row["reduction_pct"]
        columns.append(f"{delta:+.2f}%" + (" (регрессия)" if delta < 0 else "") if delta is not None else "—")
        columns.append(f'{row["speedup"]:.2f}' if row["speedup"] is not None else "—")
        lines.append("| " + " | ".join(columns) + " |")
    if failures:
        lines += ["", "Сбои и тайм-ауты", ""]
        for failure in failures:
            operation = failure.get("failedOperation") or failure.get("interruptedOperation")
            phase = f", операция `{operation}`" if operation else ""
            repeat = "прогрев" if failure.get("warmup") else f'повтор {failure.get("repeat", "—")}'
            build = failure.get("build", "baseline")
            lines.append(f'- {labels.get(build, build)}, {failure["fixture"]}, {repeat}{phase}: {failure["error"]}')
            if failure.get("observedDialog"):
                lines.append('  Зафиксировано предупреждение MSHTML «Остановить выполнение этого сценария?».')
            if diagnostic := failure.get("lastScriptError"):
                line = f', строка {diagnostic["line"]}' if "line" in diagnostic else ""
                number = f', код `0x{diagnostic["number"] & 0xffffffff:08X}`' if "number" in diagnostic else ""
                lines.append(f'  Последняя ошибка JScript на этапе `{diagnostic["stage"]}` через {diagnostic["elapsedMs"]} мс{line}{number}.')
            if failure.get("retainedRuntime"):
                lines.append(f'  Профиль с исходными артефактами сохранён в `{failure["retainedRuntime"]}`.')
    if trials:
        lines += ["", "Завершение запусков", "",
                  "| Серия | FB2 | Вариант | Прогрев | Измеряемые запуски |",
                  "|---|---|---|---|---|"]
        for row in trials:
            phases = []
            for name in ("warmups", "measured"):
                phase = row[name]
                parts = [f'{phase["statuses"].get("PASS", 0)}/{phase["expected"]} завершено']
                parts.extend(f"{status} {count}" for status, count in sorted(phase["statuses"].items())
                             if status != "PASS")
                if phase["missing"]:
                    parts.append(f'без конечного статуса {phase["missing"]}')
                phases.append(", ".join(parts))
            lines.append(f'| {Path(row["run"]).name} | {row["fixture"]} | {labels.get(row["build"], row["build"])} | '
                         f'{phases[0]} | {phases[1]} |')
    if source_memory:
        lines += ["", f"Фазовых замеров памяти: {len(source_memory)}. Строки сохраняют номер прогона, "
                  "признак прогрева и результат процесса. [Протокол памяти](source-memory.tsv)"]
    (args.output / "measurements.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    write_acceptance(args.output / "acceptance.md", results, failures, labels, fixture_checksums)


if __name__ == "__main__":
    main()
