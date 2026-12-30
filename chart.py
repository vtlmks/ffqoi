#!/usr/bin/env python3
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT

from decimal import Decimal
from itertools import takewhile
from pathlib import Path
from typing import NamedTuple

import matplotlib

matplotlib.use("Agg")

import matplotlib.pyplot as plt
from matplotlib.ticker import MaxNLocator, PercentFormatter

ROOT = Path(__file__).resolve().parent
THEMES = {
	"light": {"background": "#ffffff", "ink": "#1f2328", "muted": "#4b5764", "grid": "#d8dee4", "border": "#798592", "gain": "#08776c", "loss": "#a33b40"},
	"dark": {"background": "#0d1117", "ink": "#c9d1d9", "muted": "#9198a1", "grid": "#21262d", "border": "#3d444d", "gain": "#42ad9e", "loss": "#c76b6b"},
}


class Throughput(NamedTuple):
	category: str
	ffqoi: Decimal
	blend2d: Decimal
	gain: Decimal


def read_table(readme, header):
	lines = iter(readme.splitlines())
	for line in lines:
		if line == header:
			break
	else:
		raise ValueError(f"missing table with header {header}")

	next(lines)
	return [
		[cell.strip().strip("*") for cell in line.strip("|").split("|")]
		for line in takewhile(lambda line: line.startswith("|"), lines)
	]


def read_results(path):
	readme = path.read_text(encoding="utf-8")
	totals = read_table(readme, "| Decoder | MP/s | Core cycles/pixel | Effective GHz |")
	overall = {decoder.split()[0]: Decimal(speed) for decoder, speed, _, _ in totals}
	rows = read_table(readme, "| Category | Images | ffqoi MP/s | Blend2D MP/s | ffqoi advantage |")
	categories = [
		Throughput(category, Decimal(ffqoi), Decimal(blend2d), Decimal(gain.rstrip("%").replace("\u2212", "-")))
		for category, _, ffqoi, blend2d, gain in rows
	]
	gain = (overall["ffqoi"] / overall["Blend2D"] - 1) * 100
	return [Throughput("Overall", overall["ffqoi"], overall["Blend2D"], gain)] + sorted(categories, key=lambda row: row.gain)


def draw(results, theme, output):
	positions = [0] + [i + 0.45 for i in range(1, len(results))]
	top, bottom = -0.57, positions[-1] + 0.58
	header, footer = 1.12, 0.77
	height = header + (bottom - top) * 0.33 + footer
	fig, ax = plt.subplots(figsize=(10.5, height), facecolor=theme["background"])
	fig.subplots_adjust(left=0.177, right=0.755, top=1 - header / height, bottom=footer / height)
	ax.set_facecolor(theme["background"])

	columns_right = (0.852, 0.974)
	for x, decoder in zip(columns_right, ("ffqoi", "Blend2D"), strict=True):
		fig.text(x, 1 - (header - 0.12) / height, f"{decoder} MP/s", ha="right", fontsize=9, weight="bold", color=theme["ink"])

	gains = [float(row.gain) for row in results]
	colors = [theme["gain"] if gain >= 0 else theme["loss"] for gain in gains]
	bars = ax.barh(positions, gains, height=0.61, color=colors)
	ax.bar_label(bars, labels=[f"{row.gain:+.1f}%" for row in results], padding=5, fontsize=9, color=theme["ink"])
	for y, row in zip(positions, results, strict=True):
		for x, speed in zip(columns_right, (row.ffqoi, row.blend2d), strict=True):
			ax.annotate(f"{speed:,.2f}", (x, y), xycoords=(fig.transFigure, ax.transData), ha="right", va="center", fontsize=9, color=theme["ink"])

	ax.set_ylim(bottom, top)
	ax.set_yticks(positions, [row.category for row in results])
	ax.get_yticklabels()[0].set_weight("bold")
	ax.tick_params(axis="y", length=0, pad=9, labelsize=10, colors=theme["ink"])
	ax.tick_params(axis="x", length=0, pad=5, labelsize=9, colors=theme["muted"])
	ax.xaxis.set_major_locator(MaxNLocator(nbins=5, steps=[1, 2, 2.5, 5, 10]))
	ax.xaxis.set_major_formatter(PercentFormatter(xmax=100, decimals=0))
	low, high = min(0, min(gains)), max(0, max(gains))
	padding = max(1, high - low) * 0.16
	ax.set_xlim(low - padding if low < 0 else 0, high + padding)
	ax.set_axisbelow(True)
	ax.grid(axis="x", color=theme["grid"], linewidth=0.8)
	ax.axvline(0, color=theme["muted"], linewidth=0.85, linestyle=(0, (3, 3)), clip_on=False)
	plot = ax.get_position()
	ax.axhline(positions[1] / 2, xmax=(columns_right[-1] - plot.x0) / plot.width, color=theme["border"], linewidth=0.75, clip_on=False)
	ax.spines[:].set_visible(False)
	ax.set_xlabel("Throughput advantage over Blend2D (%)", fontsize=10, color=theme["ink"], labelpad=8)

	fig.text(0.026, 1 - 0.14 / height, "ffqoi vs Blend2D", va="top", fontsize=20, weight="bold", color=theme["ink"])
	fig.text(0.026, 1 - 0.55 / height, "Ryzen 9 9950X3D  \u00b7  CPU boost enabled  \u00b7  QOI corpus, 2,848 images  \u00b7  ffqoi first", va="top", fontsize=10, color=theme["muted"])
	fig.text(0.026, 0.13 / height, "Total pixels / sum of per-image mean decode times  \u00b7  5 timed decodes per image  \u00b7  GCC 16.2.0", fontsize=9, color=theme["muted"])
	output.parent.mkdir(parents=True, exist_ok=True)
	fig.savefig(output, facecolor=theme["background"], metadata={"Title": "ffqoi vs Blend2D", "Date": None})
	plt.close(fig)


if __name__ == "__main__":
	plt.rcParams.update({"font.family": "DejaVu Sans", "svg.hashsalt": "ffqoi-throughput"})
	results = read_results(ROOT / "README.md")
	for name, theme in THEMES.items():
		draw(results, theme, ROOT / "charts" / f"throughput-advantage-{name}.svg")
