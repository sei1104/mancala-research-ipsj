"""Run with python3 src/analysis/plot_results.py (requires matplotlib)."""
import argparse
from collections import defaultdict
from collect_results import add_experiment_options, experiment_root, run_paths
import json
import re
from statistics import median

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from plot_axes import rank_axis

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--game", choices=("basic", "kalah"), default="basic")
parser.add_argument("--rule", choices=("no_move_loses", "empty_own_pits_wins", "kalah"))
add_experiment_options(parser)
parser.add_argument("--hostname", help="filter single-node runs by host (default: all hosts)")
parser.add_argument("--metrics", choices=("true", "false"), help="metrics mode")
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--by-board", action="store_true", help="Plot elapsed time for each board")
mode.add_argument("--board", type=int, nargs=2, metavar=("M", "N"), help="Plot one board")
args = parser.parse_args()
by_board = args.by_board or args.board is not None

root = experiment_root(parser, args)
out = root / "figures"
if args.game == "kalah":
    if args.rule not in (None, "kalah"):
        parser.error("Basic Mancala rules require --game basic")
    out /= "kalah"
elif args.rule == "kalah":
    parser.error("Use --game kalah for Kalah")
elif args.rule == "empty_own_pits_wins":
    out /= args.rule

metrics_modes = set()
out.mkdir(parents=True, exist_ok=True)
times = defaultdict(list)
memory = defaultdict(list)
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
            "max_rank_peak_rss_gb": str(
                record["memory"]["max_rank_peak_rss_bytes"] / 1e9
            ),
            "git_commit": provenance["git_commit"],
        }

    if by_board or args.game == "kalah":
        return

    # Legacy Markdown records under docs/results.
    for path in sorted(root.rglob("*.md")):
        for block in re.findall(r"```ini\n(.*?)```", path.read_text(), re.S):
            d = dict(line.split("=", 1) for line in block.splitlines()
                     if "=" in line)
            if "hostname" in d and "max_rank_peak_rss_gb" in d:
                yield path, d


if args.game == "kalah":
    program, rule, title = "kalah_ygm", "kalah", "Kalah"
else:
    program, rule, title = "basic_mancala_ygm", args.rule or "no_move_loses", "Basic Mancala"
    if rule == "empty_own_pits_wins":
        title = "Basic Mancala (empty own pits wins)"

for path, d in normalized_records():
    if d["dump_states"] != "false":
        continue
    board = int(d["m"]), int(d["n"])
    nodes, ranks = int(d["node_count"]), int(d["rank_count"])
    if by_board and nodes != 1:
        continue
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
    times[board, nodes, ranks].append(float(d["elapsed_seconds"]))
    memory[board, nodes, ranks].append(float(d["max_rank_peak_rss_gb"]))

plt.rcParams.update({"font.size": 10, "pdf.fonttype": 42})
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
    for ext in ("pdf", "png"):
        ax.figure.savefig(out / f"{name}.{ext}", dpi=220)
    plt.close(ax.figure)


def plot_board(board):
    m, n = board
    ranks = sorted(rank for key, nodes, rank in times if key == board and nodes == 1)
    samples = [times[board, 1, rank] for rank in ranks]
    elapsed = [median(group) for group in samples]
    low = [value - min(group) for value, group in zip(elapsed, samples)]
    high = [max(group) - value for value, group in zip(elapsed, samples)]
    ax = axes("MPI ranks", "Elapsed time (s)")
    ax.figure.set_size_inches(6.4, 3.8)
    ax.set_title(f"{title}   (m, n) = ({m}, {n})   ·   1 node")
    ax.errorbar(ranks, elapsed, yerr=[low, high], color="#0072B2",
                marker="o", markersize=5, capsize=3, linewidth=1.7)
    rank_axis(ax, ranks)
    ax.set_ylim(bottom=0)
    for ext in ("pdf", "png"):
        ax.figure.savefig(out / f"m{m}_n{n}.{ext}", dpi=220)
    plt.close(ax.figure)


def plot_measured():
    """Use measured boards and layouts instead of the fixed manuscript series."""
    outputs = []

    def export(ax, path, subtitle):
        ax.set_title(f"{title} · {subtitle}", fontsize=11)
        ax.legend(frameon=False, fontsize=8, ncol=2)
        for ext in ("pdf", "png"):
            ax.figure.savefig(path.with_suffix("." + ext), dpi=220)
        plt.close(ax.figure)
        outputs.append(path)

    ax = axes("Pits per side $m$", "Reachable states")
    if len(set(states.values())) > 1:
        ax.set_yscale("log")
    else:
        ax.set_ylim(bottom=0)
    ax.set_xticks(sorted({m for m, n in states}))
    for i, n in enumerate(sorted({n for m, n in states})):
        pits = sorted(m for m, stones in states if stones == n)
        color, marker = styles[i % len(styles)]
        ax.plot(pits, [states[m, n] for m in pits], color=color, marker=marker,
                label=f"n={n}")
    export(ax, out / "states", "Reachable states")

    for speed in (False, True):
        series = {}
        for board in sorted(states):
            ranks = sorted(r for b, nodes, r in times if b == board and nodes == 1)
            if not ranks:
                continue
            if speed:
                if 1 not in ranks or len(ranks) < 2:
                    continue
                base = median(times[board, 1, 1])
                values = [base / median(times[board, 1, r]) for r in ranks]
            else:
                values = [median(memory[board, 1, r]) for r in ranks]
            series[board] = ranks, values
        name = "speedup" if speed else "memory"
        if not series:
            print(f"Skipping {name}: insufficient single-node measurements")
            continue
        ax = axes("MPI ranks (1 node)",
                  "Speedup vs. 1 rank" if speed else "Max. rank peak RSS (GB)")
        ticks = sorted({r for ranks, _ in series.values() for r in ranks})
        ax.figure.set_size_inches(6.4, 3.8)
        rank_axis(ax, ticks)
        if speed:
            ax.plot(ticks, ticks, "--", color=".55", label="Ideal")
        for i, (board, (ranks, values)) in enumerate(series.items()):
            color, marker = styles[i % len(styles)]
            ax.plot(ranks, values, color=color, marker=marker, label=str(board))
        ax.set_ylim(bottom=0)
        export(ax, out / name, "1 node")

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
    print(f"Wrote {len(outputs)} plots (PDF and PNG) to {out}")


if not states:
    parser.error(f"No matching completed {program} runs for {rule} in {root}")
# Keep the original paper layout only for its complete benchmark dataset.
paper = (rule == "no_move_loses" and args.experiment == "dxlgpu"
         and all((board, 1, 1) in times for board in [(4, 3), (5, 4), (6, 3)])
         and all(((6, 3), nodes, ranks) in times for nodes, ranks in [(1, 16), (2, 32)]))
if not by_board and not paper:
    plot_measured()
    raise SystemExit


if by_board:
    available = {board for board, nodes, rank in times}
    selected = {tuple(args.board)} if args.board else available
    if not available:
        parser.error("No matching single-node JSON records")
    if selected - available:
        parser.error(f"No measurements for boards {sorted(selected - available)}")
    out = out / "by_board"
    out.mkdir(exist_ok=True)
    for board in sorted(selected):
        plot_board(board)
    print(f"Wrote {len(selected)} board plots (PDF and PNG) to {out}")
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
        for ext in ("pdf", "png"):
            ax.figure.savefig(out / f"{name}.{ext}", dpi=300)
        plt.close(ax.figure)

    ax = paper_axes("Pits per side $m$", "Reachable states")
    ax.set_yscale("log")
    ax.set_yticks([10**i for i in range(1, 11, 2)])
    ax.set_ylim(6, 3e10)
    ax.set_xticks(sorted({m for m, n in states}))
    for n, (color, marker) in enumerate(styles, 1):
        x = sorted(m for m, k in states if k == n)
        ax.plot(x, [states[m, n] for m in x], color=color, marker=marker,
                ms=6, lw=1.7, markeredgecolor="white", markeredgewidth=.65,
                label=f"$n={n}$")
    export(ax, "states", 4)

    boards = [(4, 3), (5, 4), (6, 3)]
    for speed in (True, False):
        ax = paper_axes("MPI ranks (1 node)",
                        "Speedup vs. 1 rank" if speed else "Max. rank peak RSS (GB)")
        ax.set_xticks([1, 2, 4, 6, 8, 10, 12, 14, 16])
        ax.set_xlim(.6, 19.2 if speed else 16.5)
        if speed:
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
        else:
            ax.set_yscale("log")
            ticks = [.05, .1, .5, 1, 5, 10, 50, 100]
            ax.set_yticks(ticks, labels=list(map(str, ticks)))
            ax.minorticks_off()
        for i, b in enumerate(boards):
            x = sorted(r for board, nodes, r in times if board == b and nodes == 1)
            base = median(times[b, 1, 1])
            y = [base / median(times[b, 1, r]) if speed else median(memory[b, 1, r]) for r in x]
            color, marker = styles[i]
            # Alternate markers without shifting the measured coordinates.
            if speed:
                series[b] = dict(zip(x, y))
            step = (i - 1, 2) if speed and i else 1
            ax.plot(x, y, color=color, marker=marker, ms=[4.5, 6, 6][i], markevery=step,
                    markerfacecolor=color, markeredgecolor="white", markeredgewidth=.5,
                    linestyle=["-", "-", "--"][i], lw=[1.6, 2, 1.6][i],
                    label=str(b))
            if speed:
                ax.annotate(f"{y[-1]:.2f}×", (x[-1], y[-1]),
                            xytext=(5, [0, -6, 6][i]), textcoords="offset points",
                            ha="left", va="center", color=color, fontsize=10)
        if speed:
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
        export(ax, "speedup" if speed else "memory", 3)

ax = axes("Nodes / total MPI ranks", "Elapsed time (s), (m, n) = (6, 3)")
for i, (nodes, ranks) in enumerate([(1, 1), (1, 16), (2, 32)]):
    values = times[(6, 3), nodes, ranks]
    ax.scatter([i] * len(values), values, color=styles[i][0])
    for value in values:
        ax.annotate(f"{value:,.0f}", (i, value), (7, -3), textcoords="offset points")
ax.set(xticks=[0, 1, 2], xticklabels=["1 / 1", "1 / 16", "2 / 32"], xlim=(-.4, 2.55), yscale="log")
ax.scatter([], [], color=".35", label="One point per run")
save(ax, "nodes")
