"""Plot Phase D medians as standalone SVG files."""

import argparse
from html import escape
import json
from pathlib import Path


METRICS = (
    ("open_document_ms", "Открытие документа", "bytes", 1e-3, "с"),
    ("open_document_ms", "Открытие по числу абзацев", "paragraphs", 1e-3, "с"),
    ("workload_open_document_ms", "Открытие в комплексном сценарии", "bytes", 1e-3, "с"),
    ("workload_open_document_ms", "Открытие в зависимости от числа абзацев", "paragraphs", 1e-3, "с"),
    ("open_to_first_response_ms", "Первый ответ главного окна", "bytes", 1e-3, "с"),
    ("workload_type_ready_ms", "Обработка сообщений после ввода", "paragraphs", 1, "мс"),
    ("workload_type_to_ready_ms", "Ввод и обработка сообщений", "paragraphs", 1, "мс"),
    ("workload_paste_large_ms", "Вставка 2 048 строк", "bytes", 1e-3, "с"),
    ("workload_find_after_edit_ms", "Поиск после правки", "paragraphs", 1e-3, "с"),
    ("workload_replace_all_ms", "Массовая замена", "bytes", 1e-3, "с"),
    ("workload_tree_ms", "Построение дерева", "sections", 1e-3, "с"),
    ("workload_tree_branch_insert_ms", "Обновление дерева после вставки раздела", "sections", 1, "мс"),
    ("workload_tree_branch_remove_ms", "Обновление дерева после удаления раздела", "sections", 1, "мс"),
    ("workload_save_ms", "Сохранение", "bytes", 1e-3, "с"),
    ("workload_body_source_ms", "Тело → Код", "bytes", 1e-3, "с"),
    ("workload_source_body_edited_ms", "Код → Тело после правки", "bytes", 1e-3, "с"),
    ("workload_recovery_ui_max_ms", "Наибольшая задержка UI при recovery", "bytes", 1e-3, "с"),
    ("workload_integrated_ms", "Комплексный сценарий", "bytes", 1e-3, "с"),
    ("workload_ui_observed_wait_ms", "Наблюдаемая суммарная задержка UI", "bytes", 1e-3, "с"),
    ("open_peak_private_bytes", "Пиковые Private Bytes при открытии", "bytes", 1 / 1024**2, "МиБ"),
    ("workload_open_document_peak_private_bytes", "Пиковые Private Bytes при открытии в сценарии", "bytes", 1 / 1024**2, "МиБ"),
    ("workload_integrated_peak_private_bytes", "Пиковые Private Bytes при редактировании", "bytes", 1 / 1024**2, "МиБ"),
)
LABELS = {"bytes": "Размер FB2, МиБ", "paragraphs": "Абзацы", "sections": "Разделы"}
COLORS = {"baseline": "#95511e", "optimized": "#007a77"}


def render(path, title, x_label, y_unit, series, labels):
    left, right, top, bottom = 90, 700, 126, 361
    x_max = max(point[0] for points in series.values() for point in points) or 1
    y_max = max(point[3] for points in series.values() for point in points) or 1
    y_max *= 1.08

    def vertical(value):
        return bottom - (bottom - top) * value / y_max

    parts = [
        '<svg xmlns="http://www.w3.org/2000/svg" width="740" height="430" viewBox="0 0 740 430">',
        '<rect width="740" height="430" fill="#fff"/>',
        '<g font-family="Segoe UI,Arial,sans-serif" fill="#17212b">',
        f'<text x="30" y="36" font-size="22" font-weight="600">{escape(title)}</text>',
        '<text x="31" y="93" font-size="12">Медиана и диапазон от минимума до максимума</text>',
        f'<text x="26" y="{top-12}" font-size="13">{escape(y_unit)}</text>',
    ]
    for i in range(5):
        y = bottom - (bottom - top) * i / 4
        x = left + (right - left) * i / 4
        parts.extend((
            f'<path d="M{left} {y}H{right}" fill="none" stroke="#d9e1e7"/>',
            f'<text x="{left-10}" y="{y+4}" text-anchor="end" font-size="12">{y_max*i/4:.3g}</text>',
            f'<path d="M{x} {top}V{bottom}" fill="none" stroke="#edf0f3"/>',
            f'<text x="{x}" y="{bottom+19}" text-anchor="middle" font-size="12">{x_max*i/4:.4g}</text>',
        ))
    for index, (build, points) in enumerate(series.items()):
        label, color = labels[build], COLORS[build]
        legend = 31 + index * 175
        points = sorted(points)
        positions = [(left + (right-left)*x/x_max, vertical(y)) for x, y, *_ in points]
        parts.append(f'<path d="M{legend} 64h20" stroke="{color}" stroke-width="3"/>')
        parts.append(f'<text x="{legend+28}" y="68" font-size="14">{escape(label)}</text>')
        if len(positions) > 1:
            stroke = " ".join(f"{x:.2f},{y:.2f}" for x, y in positions)
            parts.append(f'<polyline points="{stroke}" fill="none" stroke="{color}" stroke-width="2"/>')
        for (x, y), (measurement_x, measurement_y, minimum, maximum, count) in zip(positions, points):
            if minimum != maximum:
                high, low = vertical(maximum), vertical(minimum)
                parts.append(f'<path d="M{x:.2f} {high:.2f}V{low:.2f}M{x-4:.2f} {high:.2f}h8'
                             f'M{x-4:.2f} {low:.2f}h8" stroke="{color}" fill="none"/>')
            parts.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="4" fill="{color}">'
                         f'<title>{measurement_x:.4g}, {measurement_y:.4g} {escape(y_unit)} '
                         f'[{minimum:.4g}–{maximum:.4g}], n={count}</title></circle>')
    parts.append(f'<text x="{(left+right)/2}" y="410" text-anchor="middle" font-size="14">{escape(x_label)}</text>')
    parts.append("</g></svg>")
    path.write_text("\n".join(parts) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("measurements", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    measurements = json.loads(args.measurements.read_text(encoding="utf-8"))
    rows = measurements["results"]
    labels = measurements.get("variantLabels", {"baseline": "Baseline", "optimized": "Optimized"})
    fixtures = {Path(row["file"]).stem: row for row in json.loads(args.manifest.read_text(encoding="utf-8"))}
    for row in rows:
        fixture = fixtures.get(row["fixture"])
        if fixture and fixture["sha256"] != row["fixture_sha256"]:
            parser.error(f"The manifest does not match the measurements for {row['fixture']}")
    for metric, title, axis, scale, unit in METRICS:
        series = {}
        for build in COLORS:
            points = []
            for row in rows:
                if row["metric"] != metric or not row[build] or row["fixture"] not in fixtures:
                    continue
                x = fixtures[row["fixture"]][axis]
                if axis == "bytes":
                    x /= 1024**2
                stats = row[build]
                points.append((x, stats["median"] * scale, stats["min"] * scale, stats["max"] * scale, stats["n"]))
            if points:
                series[build] = points
        if series:
            render(args.output / f"{metric}-by-{axis}.svg", title, LABELS[axis], unit, series, labels)


if __name__ == "__main__":
    main()
