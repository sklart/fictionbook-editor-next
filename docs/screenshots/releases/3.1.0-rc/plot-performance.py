"""Построение диаграмм из зафиксированных результатов испытаний."""

import argparse
import json
import math
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
from matplotlib import pyplot as plt
from matplotlib.ticker import FuncFormatter, MaxNLocator
from PIL import Image


def ru(value, digits):
    return f"{value:,.{digits}f}".replace(",", " ").replace(".", ",")


def plot(chart, destination):
    points = chart["points"]
    percent = chart["annotation"] == "percent"
    precision = 1 if percent else chart["decimals"]
    for point in points:
        before, after = point["before"], point["after"]
        if not all(math.isfinite(value) and value > 0 for value in (before, after)):
            raise ValueError(f"{chart['file']}: {point}")
        result = 100 * (before - after) / before if percent else before / after
        if round(result, precision) != point["result"]:
            raise ValueError(f"{chart['file']}: {result} ≠ {point['result']}")

    fig, axis = plt.subplots(figsize=(16, 9), dpi=100, facecolor="#f5f7fb")
    fig.subplots_adjust(left=0.105, right=0.96, top=0.73, bottom=0.15)
    fig.text(0.105, 0.927, chart["title"], fontsize=26, weight="bold", color="#18243a")
    fig.text(0.105, 0.873, chart["methodology"], fontsize=15, color="#44526a")
    axis.set_facecolor("#f5f7fb")
    axis.set_axisbelow(True)
    axis.grid(axis="y", color="#d9e0ea", linewidth=1)
    axis.spines[["top", "right", "left"]].set_visible(False)
    axis.spines["bottom"].set_color("#aab7ca")
    axis.tick_params(axis="both", length=0, pad=10, colors="#24324a", labelsize=15)
    axis.set_ylabel(f"Время, {chart['unit']}", fontsize=16, labelpad=14, color="#24324a")
    axis.yaxis.set_major_locator(MaxNLocator(nbins=5, integer=True))
    axis.yaxis.set_major_formatter(FuncFormatter(lambda value, _: ru(value, 0)))

    x = list(range(len(points)))
    peak = max(point[key] for point in points for key in ("before", "after"))
    axis.set_ylim(0, peak * 1.26)
    axis.set_xlim(-0.55, len(points) - 0.45)
    axis.set_xticks(x, [point["label"] for point in points])
    for key, shift, color, label in zip(
        ("before", "after"), (-0.18, 0.18), ("#526581", "#007570"), chart["series"]
    ):
        values = [point[key] for point in points]
        bars = axis.bar([i + shift for i in x], values, width=0.32, color=color, label=label)
        axis.bar_label(bars, [ru(value, chart["decimals"]) for value in values],
                       padding=6, fontsize=15, color="#18243a")
    for i, point in enumerate(points):
        number = ru(point["result"], precision)
        tag = f"−{number}%" if percent else f"×{number}"
        axis.annotate(tag, (i, max(point["before"], point["after"]) + peak * 0.15),
                      ha="center", va="center", color="#005b58", weight="bold", fontsize=17)
    axis.legend(loc="lower left", bbox_to_anchor=(-0.01, 1.02), ncols=2, frameon=False,
                fontsize=15, labelcolor="#24324a")
    output = destination / chart["file"]
    fig.savefig(output, metadata={"Software": "FBE Next"})
    plt.close(fig)
    with Image.open(output) as png:
        if png.size != (1600, 900) or png.format != "PNG":
            raise ValueError(output)
        png.verify()


def main():
    root = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=root)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    charts = json.loads((root / "performance.json").read_text(encoding="utf-8"))
    if [len(chart["points"]) for chart in charts] != [3, 3, 4, 2]:
        raise ValueError("Неполный набор измерений")
    for chart in charts:
        plot(chart, args.output)


if __name__ == "__main__":
    main()
