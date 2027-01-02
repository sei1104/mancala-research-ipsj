"""Render the dense visited-table estimates in docs/img with Matplotlib."""

from math import comb
from pathlib import Path
import re

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.colors import LinearSegmentedColormap, LogNorm
from matplotlib.patches import Rectangle
from matplotlib.ticker import NullLocator

from plot_axes import save_png_svg


GAMES = {
    "mancala-basic": "マンカラ・ベーシック",
    "kalah": "カラハ",
}
PITS = range(2, 9)
STONES = range(8, 0, -1)
UNITS = ("B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB", "ZiB")
UINT64_MAX = 2**64 - 1
OUTPUT = Path(__file__).resolve().parents[2] / "docs" / "img"


def table_bytes(game, m, n):
    stones = 2 * m * n
    if game == "kalah":
        return 3 * comb(stones + 2 * m + 1, 2 * m + 1)
    return comb(stones + 2 * m, 2 * m)


def size_label(size):
    if size < 1024:
        return f"{size} B"
    power = (size.bit_length() - 1) // 10
    return f"{size / 1024**power:.2f} {UNITS[power]}"


def plot_panel(ax, game, scale, titles):
    for y, n in enumerate(STONES):
        for x, m in enumerate(PITS):
            size = table_bytes(game, m, n)
            level = scale.norm(float(size))
            patch = Rectangle((x, y), 1, 1, facecolor=scale.cmap(level),
                              edgecolor="white", linewidth=2)
            cell_id = f"{game}-m{m}-n{n}"
            patch.set_gid(cell_id)
            titles[cell_id] = f"m={m}, n={n} / {size:,} B"
            ax.add_patch(patch)
            marker = "*" if size > UINT64_MAX else ""
            ax.text(x + .5, y + .5, f"{size_label(size)}{marker}", ha="center",
                    va="center", weight="bold",
                    color="white" if level > .60 else "#16324b")

    ax.set(xlim=(0, len(PITS)), ylim=(len(STONES), 0),
           xlabel="片側の穴数 m", ylabel="各穴の初期石数 n")
    ax.set_xticks([i + .5 for i in range(len(PITS))], labels=PITS)
    ax.set_yticks([i + .5 for i in range(len(STONES))], labels=STONES)
    ax.tick_params(length=0)
    ax.spines[:].set_visible(False)
    ax.set_title(f"{GAMES[game]} · 訪問済み配列の容量", pad=12, weight="bold")


def plot_heatmap(name, games, scale):
    panels = len(games)
    fig = plt.figure(figsize=(10.5, 4.1 * panels + 1.1), layout="constrained")
    grid = fig.add_gridspec(panels + 2, 1, height_ratios=[4.0] * panels + [.17, .45])
    titles = {}
    for row, game in enumerate(games):
        plot_panel(fig.add_subplot(grid[row]), game, scale, titles)

    bar = fig.colorbar(scale, cax=fig.add_subplot(grid[panels]), orientation="horizontal")
    bar.set_ticks([1024.0**i for i in range(1, len(UNITS))],
                  labels=[f"1 {unit}" for unit in UNITS[1:]])
    bar.ax.xaxis.set_minor_locator(NullLocator())
    bar.ax.tick_params(length=0)
    bar.outline.set_visible(False)
    bar.set_label("全 MPI ランク合計 · 1 ID あたり 1 バイト · 対数尺度")

    notes = fig.add_subplot(grid[-1])
    notes.set_axis_off()
    notes.text(0, .91, "* 付きの容量は配列長が 64 ビットの上限を超え、現行の dense 方式では確保できません。"
               "\n到達しない局面の ID も含みます。BFS の探索キューや通信バッファは別途メモリを使います。",
               va="top", fontsize=9, linespacing=1.65)

    path = OUTPUT / f"{name}-visited-memory-heatmap.png"
    save_png_svg(fig, path, 220)
    plt.close(fig)

    # Preserve the original SVG hover labels with exact byte counts.
    svg = path.with_suffix(".svg")
    content = svg.read_text(encoding="utf-8")
    content = re.sub(r'<g id="((?:mancala-basic|kalah)-m\d+-n\d+)">',
                     lambda match: f"{match[0]}<title>{titles[match[1]]}</title>",
                     content)
    svg.write_text(content, encoding="utf-8")


def main():
    plt.rcParams.update({
        "font.size": 10,
        "font.family": ["DejaVu Sans", "Noto Sans CJK JP"],
        "svg.hashsalt": "visited-memory",
    })
    blues = plt.get_cmap("Blues")
    cmap = LinearSegmentedColormap.from_list(
        "visited-memory-blues", [blues(.08 + .87 * i / 255) for i in range(256)]
    )
    scale = plt.cm.ScalarMappable(norm=LogNorm(vmin=2**6, vmax=2**74), cmap=cmap)
    for game in GAMES:
        plot_heatmap(game, (game,), scale)
    plot_heatmap("comparison", tuple(GAMES), scale)


if __name__ == "__main__":
    main()
