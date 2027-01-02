"""Run with python3 src/analysis/plot_results.py (requires matplotlib)."""
import argparse
from collections import defaultdict
from collect_results import add_game_options, select_game
from collect_results import add_experiment_options, experiment_root, run_paths
import json
from collect_results import legacy_records
from statistics import median

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from plot_axes import save_png_svg, save_variants, rank_axis, save_speedup
from plot_multi_node import plot_multi_node

parser = argparse.ArgumentParser(description=__doc__)
add_game_options(parser)
add_experiment_options(parser)
parser.add_argument("--hostname", help="filter single-node runs by host (default: all hosts)")
parser.add_argument("--metrics", choices=("true", "false"), help="metrics mode")
parser.add_argument("--single-node-only", action="store_true", help="skip multi-node figures")
parser.add_argument("--split-metrics", action="store_true", help="use a metrics-specific output directory")
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--by-board", action="store_true", help="Plot elapsed time for each board")
mode.add_argument("--board", type=int, nargs=2, metavar=("M", "N"), help="Plot one board")
args = parser.parse_args()
by_board = args.by_board or args.board is not None

root = experiment_root(parser, args)
program, figure_dir = select_game(parser, args)
out = root / "figures" / figure_dir

if args.split_metrics:
    if not args.metrics:
        parser.error("--split-metrics requires --metrics")
    out /= f"metrics_{args.metrics}"

metrics_modes = set()
out.mkdir(parents=True, exist_ok=True)
times = defaultdict(list)
board_times = defaultdict(list)
states = {}


def normalized_records():
    # Structured records written by search_report::save.
    for path in run_paths(root):
        record = json.loads(path.read_text(encoding="utf-8"))
        if record.get("status") != "completed":
            continue
        board = record["board"]
        result = record["result"]
        environment = record["environment"]
        output = record["output"]
        provenance = record["provenance"]
        yield path, {
            "program": record["program"],
            "rule": board["rule"],
            "metrics": str(output["metrics"]).lower(),
            "dump_states": str(output["dump_states"]).lower(),
            "m": str(board["pits"]),
            "n": str(board["stones"]),
            "node_count": str(environment["node_count"]),
            "rank_count": str(environment["rank_count"]),
            "hostname": ",".join(environment["node_hostnames"]),
            "state_count": str(result["state_count"]),
            "elapsed_seconds": str(result["elapsed_seconds"]),
            "git_commit": provenance["git_commit"],
        }

    if args.game != "basic":
        return

    yield from legacy_records(root)


rule = args.rule
title = {
    "mancala_basic": "Mancala Basic",
    "kalah": "Kalah",
    "no_move_loses": "Basic Mancala",
    "empty_own_pits_wins": "Basic Mancala (empty own pits wins)",
}[rule]

for path, d in normalized_records():
    if d["dump_states"] != "false":
        continue
    board = int(d["m"]), int(d["n"])
    nodes, ranks = int(d["node_count"]), int(d["rank_count"])
    if args.board and board != tuple(args.board):
        continue
    if (d["program"], d["rule"]) != (program, rule):
        continue
    if args.metrics and d["metrics"] != args.metrics:
        continue
    if nodes == 1:
        if args.hostname and d["hostname"] != args.hostname:
            continue
    metrics_modes.add(d["metrics"])
    if len(metrics_modes) > 1:
        parser.error("Mixed metrics settings: select --metrics true or false")
    count = int(d["state_count"])
    if states.setdefault(board, count) != count:
        raise ValueError(f"Inconsistent state count for {board} in {path}")
    elapsed = float(d["elapsed_seconds"])
    if elapsed <= 0:
        raise ValueError(f"Non-positive elapsed time in {path}")
    times[board, nodes, ranks].append(elapsed)
    if by_board and nodes == 1 and path.suffix == ".json":
        board_times[board, ranks].append(elapsed)

plt.rcParams.update({"font.size": 10})
styles = [("#0072B2", "o"), ("#D55E00", "s"), ("#008466", "^"), ("#87489b", "D")]


def axes(x, y):
    _, ax = plt.subplots(figsize=(4.7, 3.25), layout="constrained")
    ax.set(xlabel=x, ylabel=y)
    ax.spines[["top", "right"]].set_visible(False)
    ax.grid(axis="y", alpha=.25)
    ax.set_axisbelow(True)
    return ax


def save(ax, name):
    ax.legend(frameon=False, fontsize=9)
    save_variants(ax.figure, out / f"{name}", 220)
    plt.close(ax.figure)


def plot_board(board):
    m, n = board
    ranks = sorted(rank for key, rank in board_times if key == board)
    samples = [board_times[board, rank] for rank in ranks]
    elapsed = [median(group) for group in samples]
    low = [value - min(group) for value, group in zip(elapsed, samples)]
    high = [max(group) - value for value, group in zip(elapsed, samples)]
    ax = axes("MPI ranks", "Elapsed time (s) · log scale")
    ax.figure.set_size_inches(6.4, 3.8)
    ax.set_title(f"{title}   (m, n) = ({m}, {n})   ·   1 node")
    ax.errorbar(ranks, elapsed, yerr=[low, high], color="#0072B2",
                marker="o", markersize=5, capsize=3, linewidth=1.7)
    rank_axis(ax, ranks)
    ax.set_yscale("log")
    save_variants(ax.figure, out / f"m{m}_n{n}", 220)
    plt.close(ax.figure)


def plot_states():
    from matplotlib.colors import PowerNorm
    from matplotlib.patches import Rectangle

    pits = sorted({m for m, _ in states})
    stones = sorted({n for _, n in states}, reverse=True)
    cols, rows = len(pits), len(stones)
    width = max(1.4, .13 * len(f"{max(states.values()):,}") + .35)
    fig, ax = plt.subplots(figsize=(max(4.4, 1 + cols * width), max(2.4, 1.4 + rows * .85)),
                           layout="constrained")
    # A power scale preserves contrast across boards with very different counts.
    norm = PowerNorm(.2, vmin=0, vmax=max(1, max(states.values())))
    for y, n in enumerate(stones):
        for x, m in enumerate(pits):
            count = states.get((m, n))
            level = .08 + .87 * norm(count) if count is not None else 0
            color = plt.cm.Blues(level) if count is not None else "#f0f1f3"
            ax.add_patch(Rectangle((x, y), 1, 1, facecolor=color, edgecolor="white", lw=2))
            ax.text(x+.5, y+.5, f"{count:,}" if count is not None else "—",
                    ha="center", va="center", weight="bold",
                    color="white" if level > .6 else "#16324b")
    ax.set(xlim=(0, cols), ylim=(rows, 0), xlabel="Pits per side $m$",
           ylabel="Initial stones per pit $n$")
    ax.set_xticks([i+.5 for i in range(cols)], labels=pits)
    ax.set_yticks([i+.5 for i in range(rows)], labels=stones)
    ax.tick_params(length=0)
    ax.spines[:].set_visible(False)
    ax.set_title(f"{title} · Reachable states", pad=12, weight="bold")
    save_png_svg(fig, out / "states.png", 220)
    plt.close(fig)


def plot_measured():
    """Use measured boards and layouts instead of the fixed manuscript series."""
    outputs = []

    def export(ax, path, subtitle):
        ax.set_title(f"{title} · {subtitle}", fontsize=11)
        ax.legend(frameon=False, fontsize=8, ncol=2)
        save_variants(ax.figure, path, 220)
        plt.close(ax.figure)
        outputs.extend([path, path.with_name(path.name + "_log")])

    series = {}
    for board in sorted(states):
        ranks = sorted(r for b, nodes, r in times if b == board and nodes == 1)
        if 1 not in ranks or len(ranks) < 2:
            continue
        base = median(times[board, 1, 1])
        values = [base / median(times[board, 1, r]) for r in ranks]
        series[board] = ranks, values
    if not series:
        print("Skipping speedup: insufficient single-node measurements")
    else:
        ax = axes("MPI ranks (1 node)", "Speedup vs. 1 rank")
        ticks = sorted({r for ranks, _ in series.values() for r in ranks})
        ax.figure.set_size_inches(6.4, 3.8)
        rank_axis(ax, ticks)
        ax.plot(ticks, ticks, "--", color=".55", label="Ideal")
        for i, (board, (ranks, values)) in enumerate(series.items()):
            color, marker = styles[i % len(styles)]
            ax.plot(ranks, values, color=color, marker=marker, label=str(board))
        ax.set_ylim(bottom=0)
        ax.set_title(f"{title} · Speedup (1 node)", weight="bold")
        ax.legend(frameon=False, fontsize=8, ncol=2)
        save_speedup(ax, out, 220)
        plt.close(ax.figure)
        outputs.extend([out / "speedup", out / "speedup_log"])

    boards = [b for b in sorted(states)
              if len({nodes for board, nodes, r in times if board == b}) > 1]
    if boards:
        layouts = sorted({(nodes, r) for b, nodes, r in times if b in boards})
        ax = axes("Nodes / total MPI ranks", "Elapsed time (s)")
        for i, board in enumerate(boards):
            points = [(j, t) for j, (nodes, r) in enumerate(layouts)
                      for t in times.get((board, nodes, r), [])]
            color, marker = styles[i % len(styles)]
            ax.scatter(*zip(*points), color=color, marker=marker, label=str(board))
        ax.set_xticks(range(len(layouts)), [f"{n} / {r}" for n, r in layouts])
        ax.set_yscale("log")
        export(ax, out / "nodes", "One point per run")
    else:
        print("Skipping nodes: no board measured on multiple node counts")
    print(f"Wrote {len(outputs)+1} plots to {out}")


if not states:
    parser.error(f"No matching completed {program} runs for {rule} in {root}")
if not by_board:
    plot_states()
if not args.single_node_only:
    plot_multi_node(times, out, title, styles)
# Keep the original paper layout only for its complete benchmark dataset.
paper = (rule == "no_move_loses" and args.experiment == "dxlgpu"
         and all((board, 1, 1) in times for board in [(4, 3), (5, 4), (6, 3)])
         and all(((6, 3), nodes, ranks) in times for nodes, ranks in [(1, 16), (2, 32)]))
if not by_board and not paper:
    plot_measured()
    raise SystemExit


if by_board:
    selected = {board for board, rank in board_times}
    if not selected:
        raise SystemExit(0)
    out = out / "by_board"
    out.mkdir(exist_ok=True)
    for board in sorted(selected):
        plot_board(board)
    print(f"Wrote {len(selected)} board plots (PNG and SVG) to {out}")
    raise SystemExit


# Manuscript figures. Keep the exploratory node plot in its original style.
with plt.rc_context({"font.family": "DejaVu Sans",
                     "font.size": 11.5, "axes.labelsize": 12.5,
                     "axes.edgecolor": ".35", "axes.labelpad": 5,
                     "xtick.major.size": 0, "ytick.major.size": 0,
                     "xtick.major.pad": 5, "ytick.major.pad": 5}):
    def paper_axes(x, y):
        ax = axes(x, y)
        ax.figure.set_size_inches(4.6, 3.45)
        ax.grid(axis="y", color="#cad0d6", linewidth=.65, alpha=1)
        return ax

    def export(ax, name, columns):
        ax.legend(loc="lower center", bbox_to_anchor=(.5, 1.015),
                  ncol=columns, frameon=False, fontsize=10.5,
                  columnspacing=.85, handlelength=1.55, handletextpad=.35,
                  borderaxespad=0, borderpad=0)
        if name == "speedup":
            ax.figure.suptitle(f"{title} · Speedup (1 node)", weight="bold")
            save_speedup(ax, out, 300)
        else:
            save_variants(ax.figure, out / f"{name}", 300)
        plt.close(ax.figure)

    boards = [(4, 3), (5, 4), (6, 3)]
    ax = paper_axes("MPI ranks (1 node)", "Speedup vs. 1 rank")
    ax.set_xticks([1, 2, 4, 6, 8, 10, 12, 14, 16])
    ax.set_xlim(.6, 19.2)
    fig = ax.figure
    fig.set_size_inches(4.8, 4.35)
    grid = fig.add_gridspec(2, 1, height_ratios=[3, 1])
    ax.set_subplotspec(grid[0])
    delta = fig.add_subplot(grid[1], sharex=ax)
    delta.set_xlabel(ax.get_xlabel())
    ax.set_xlabel("")
    ax.tick_params(labelbottom=False)
    series = {}
    ax.set_ylim(0, 16.5)
    ax.set_yticks(range(0, 17, 2))
    ax.plot([1, 16], [1, 16], "--", color=".45", lw=1.25)
    ax.text(10, 11, "Ideal", color=".32", ha="right", fontsize=10)
    for i, b in enumerate(boards):
        x = sorted(r for board, nodes, r in times if board == b and nodes == 1)
        base = median(times[b, 1, 1])
        y = [base / median(times[b, 1, r]) for r in x]
        color, marker = styles[i]
        # Alternate markers without shifting the measured coordinates.
        series[b] = dict(zip(x, y))
        step = (i - 1, 2) if i else 1
        ax.plot(x, y, color=color, marker=marker, ms=[4.5, 6, 6][i], markevery=step,
                markerfacecolor=color, markeredgecolor="white", markeredgewidth=.5,
                linestyle=["-", "-", "--"][i], lw=[1.6, 2, 1.6][i],
                label=str(b))
        ax.annotate(f"{y[-1]:.2f}×", (x[-1], y[-1]),
                    xytext=(5, [0, -6, 6][i]), textcoords="offset points",
                    ha="left", va="center", color=color, fontsize=10)
    a, b = series[(6, 3)], series[(5, 4)]
    ranks = sorted(a.keys() & b.keys())
    diff = [a[r] - b[r] for r in ranks]
    delta.bar(ranks, diff, width=.68,
              color=[styles[2 if d >= 0 else 1][0] for d in diff])
    delta.axhline(0, color=".35", lw=.85)
    delta.spines[["top", "right"]].set_visible(False)
    delta.set_ylabel("Difference", fontsize=10)
    delta.set_title("Speedup (6, 3) − Speedup (5, 4)", fontsize=10, pad=3)
    delta.tick_params(axis="y", labelsize=9)
    export(ax, "speedup", 3)

ax = axes("Nodes / total MPI ranks", "Elapsed time (s), (m, n) = (6, 3)")
for i, (nodes, ranks) in enumerate([(1, 1), (1, 16), (2, 32)]):
    values = times[(6, 3), nodes, ranks]
    ax.scatter([i] * len(values), values, color=styles[i][0])
    for value in values:
        ax.annotate(f"{value:,.0f}", (i, value), (7, -3), textcoords="offset points")
ax.set(xticks=[0, 1, 2], xticklabels=["1 / 1", "1 / 16", "2 / 32"], xlim=(-.4, 2.55), yscale="log")
ax.scatter([], [], color=".35", label="One point per run")
save(ax, "nodes")
