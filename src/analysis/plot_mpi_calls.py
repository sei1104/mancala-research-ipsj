"""Plot MPI calls per game and board from Linaro MAP 24.1 profiles."""

import argparse
import math
import csv
import gzip
from pathlib import Path
import re
import statistics

import xml.etree.ElementTree as ET
from collect_results import add_experiment_options, experiment_root

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from plot_axes import save_png_svg
from mpi_breakdown import save_breakdowns


def read(path):
    with gzip.open(path) as stream:
        root = ET.parse(stream).getroot()
    ranks = int(root.attrib["targetProcs"])
    nodes = int(root.attrib["nodes"])
    args = root.find(".//item[@label='MPI arguments']")
    workload = args.attrib["text"] if args is not None else root.attrib["commandLine"]
    workload = workload.removeprefix(f"-np {ranks} ")
    rows = []
    for entry in root.findall(
        ".//metric_bundle[@bundle_name='mpi_call_metrics']/metric_bundle_entry"
    ):
        name = entry.attrib["name"]
        if not name.startswith("MPI_"):
            continue
        m = {x.attrib["name"]: x.attrib for x in entry.findall("metric")}
        seconds = float(m["time_secs"]["sum"])
        calls = int(m["num_calls"]["sum"])
        rows.append(
            dict(
                file=str(path),
                nodes=nodes,
                ranks=ranks,
                workload=workload,
                function=name,
                total_calls=calls,
                calls_per_rank=calls / ranks,
                ms_per_rank=1000 * seconds / ranks,
                max_rank_ms=1000 * float(m["time_secs"]["max"]),
                us_per_call=1e6 * seconds / calls if calls else None,
                sent_bytes=int(m["bytes_sent"]["sum"]),
            )
        )
    if not rows:
        raise ValueError(f"No MPI call statistics in {path}")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_experiment_options(parser)
    parser.add_argument("--game", help="only process this game directory")
    parser.add_argument("--board", nargs=2, type=int, metavar=("M", "N"))
    parser.add_argument(
        "files", nargs="*", type=Path, help="explicit profiles (requires --out)"
    )
    parser.add_argument(
        "--out", type=Path, help="output directory for explicit profiles"
    )
    parser.add_argument(
        "--functions",
        nargs="+",
    )
    opts = parser.parse_args()
    if opts.files or opts.out:
        if not opts.files or not opts.out or opts.game or opts.board:
            parser.error("Use FILE... --out DIR together, without --game or --board.")
        plot(parser, opts.files, opts.out, opts.functions)
        return

    root = experiment_root(parser, opts)
    found = False
    for folder in sorted(root.glob("*/*/maps")):
        game, board = folder.parent.parent.name, folder.parent.name
        if game in ("figures", "derived") or (opts.game and game != opts.game):
            continue
        if not re.fullmatch(r"[0-9]+-[0-9]+", board):
            continue
        if opts.board and board != f"{opts.board[0]}-{opts.board[1]}":
            continue
        files = sorted(folder.glob("*.map"))
        if files:
            directory, label = (
                ("mancala_basic", "basic") if game == "mancala_basic" else (game, game)
            )
            plot(
                parser,
                files,
                root / "figures" / directory,
                opts.functions,
                prefix=f"{label}-{board}_",
                board_dir=folder.parent,
            )
            found = True
    if not found:
        parser.error(f"No matching profiles under {root}/<game>/<m>-<n>/maps/*.map")


def function_panels(ranks, functions, title):
    order = ["MPI_Isend", "MPI_Allreduce", "MPI_Barrier",
             "MPI_Irecv", "MPI_Issend", "MPI_Reduce"]
    names = sorted(functions, key=lambda f: order.index(f) if f in order else len(order))
    cols = min(2, len(names))
    rows = math.ceil(len(names) / cols)
    fig, axes = plt.subplots(rows, cols, figsize=(5.2 * cols, 2.55 * rows + .8),
                             squeeze=False, layout="constrained")
    fig.suptitle(title.strip(" |"), weight="bold")
    x = range(len(ranks))
    for ax, name in zip(axes.flat, names):
        ax.set_title(name.removeprefix("MPI_"), loc="left", weight="bold", fontsize=11)
        ax.set_xticks(x, labels=ranks)
        ax.set_xlim(-.15, len(ranks) - 1 + max(.65, len(ranks)*.18))
        ax.grid(axis="y", alpha=.22)
        ax.set_axisbelow(True)
        ax.spines[:].set_visible(False)
        ax.tick_params(length=0, labelsize=9)
    for ax in list(axes.flat)[len(names):]:
        ax.remove()
    for ax in axes[-1]:
        ax.set_xlabel("MPI ranks", fontsize=10)
    return fig, list(zip(axes.flat, names))


def spread(data, ranks, functions, title):
    fig, panels = function_panels(ranks, functions, title)
    x = range(len(ranks))
    for ax, name in panels:
        means = [data[p].get(name, {}).get("ms_per_rank", math.nan) for p in ranks]
        maxima = [data[p].get(name, {}).get("max_rank_ms", math.nan) for p in ranks]
        ax.fill_between(x, means, maxima, color="#489adc", alpha=.23)
        ax.plot(x, maxima, "D-", color="#317ad4", ms=5, lw=1.8, label="Maximum")
        ax.plot(x, means, "o-", color="#168467", ms=4, lw=1.8, label="Mean")
        peak = max(v for v in maxima if math.isfinite(v))
        ax.set_ylim(0, 1.18 * peak if peak else 1)
        ax.set_ylabel("Time (ms)")
        for values, offset, color in [(maxima, 5, "#2264b5"), (means, -5, "#10674f")]:
            if math.isfinite(values[-1]):
                ax.annotate(f"{values[-1]:.3f}", (len(ranks)-1, values[-1]),
                            xytext=(7, offset), textcoords="offset points",
                            va="center", color=color, fontsize=9)
    handles, labels = panels[0][0].get_legend_handles_labels()
    fig.legend(handles[::-1], labels[::-1], loc="outside lower center",
               ncol=2, frameon=False)
    return fig


def call_times(data, ranks, functions, title, log=False):
    scale = "log₂" if log else "linear"
    fig, panels = function_panels(ranks, functions, title + f"{scale}")
    for ax, name in panels:
        points = [data[p].get(name, {}) for p in ranks]
        med = [row.get("us_per_call", math.nan) for row in points]
        if log:
            med = [v if v > 0 else math.nan for v in med]
        ax.set_ylabel("Time per call (µs)")
        if not any(math.isfinite(v) for v in med):
            ax.text(.5, .5, "N/A", transform=ax.transAxes, ha="center")
            ax.set_yticks([])
            continue
        low = [row.get("min_us", math.nan) for row in points]
        high = [row.get("max_us", math.nan) for row in points]
        if log:
            ax.set_yscale("log", base=2)
            ax.yaxis.set_major_formatter("{x:g}")
            ax.margins(y=.12)
        else:
            ax.set_ylim(0, max(high_v for high_v in high if math.isfinite(high_v)) * 1.15 or 1)
        # Keep the measured median even when zero cannot be shown on the log axis.
        errors = [[v-l if not log or l > 0 else 0 for v, l in zip(med, low)],
                  [h-v for v, h in zip(med, high)]]
        ax.errorbar(range(len(ranks)), med, yerr=errors, fmt="o-", color="#317ad4",
                    ecolor="#687a90", capsize=4, elinewidth=1.2, ms=5, lw=1.8)
        if math.isfinite(med[-1]):
            ax.annotate(f"{med[-1]:.3f}", (len(ranks)-1, med[-1]),
                        xytext=(7, 0), textcoords="offset points",
                        va="center", color="#2264b5", fontsize=9)
    return fig


def call_counts(data, ranks, functions, title):
    from matplotlib.patches import Rectangle

    cols, rows = len(functions), len(ranks)
    fig, ax = plt.subplots(figsize=(max(5, 1.4 * cols + 1), max(2.5, .55 * rows + 1.5)),
                           layout="constrained")
    for x, name in enumerate(functions):
        counts = [data[p].get(name, {}).get("total_calls") for p in ranks]
        peak = max((v for v in counts if v is not None), default=0)
        for y, count in enumerate(counts):
            ratio = count / peak if peak and count is not None else 0
            color = plt.cm.Blues(.08 + .84 * ratio) if count is not None else "#eeeeee"
            ax.add_patch(Rectangle((x, y), 1, 1, facecolor=color, edgecolor="white", lw=2))
            label = "—" if count is None else f"{count:,}"
            ax.text(x+.5, y+.5, label, ha="center", va="center", weight="bold",
                    color="white" if ratio > .62 else "#102943")
    ax.set(xlim=(0, cols), ylim=(rows, 0), ylabel="MPI ranks")
    ax.set_xticks([i+.5 for i in range(cols)], [f.removeprefix("MPI_") for f in functions])
    ax.set_yticks([i+.5 for i in range(rows)], ranks)
    ax.xaxis.tick_top()
    ax.tick_params(length=0, pad=6)
    ax.spines[:].set_visible(False)
    ax.set_title(title + "Total calls across ranks", pad=14, weight="bold")
    ax.set_xlabel("Color scale per function", fontsize=9, color="#526578")
    return fig


def plot(parser, files, out, functions, prefix="", board_dir=None):
    rows = [r for p in sorted({p.resolve() for p in files}) for r in read(p)]
    if len({(r["nodes"], r["workload"]) for r in rows}) != 1:
        parser.error(
            f"{files[0].parent}: Separate different node counts or MPI application arguments."
        )
    csv_path = out / "csv" / f"{prefix}calls.csv"
    csv_path.parent.mkdir(parents=True, exist_ok=True)
    with csv_path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    ranks = sorted({r["ranks"] for r in rows})
    functions = functions or ["MPI_Isend", "MPI_Issend", "MPI_Irecv",
                              "MPI_Allreduce", "MPI_Barrier", "MPI_Reduce"]
    selected = [f for f in functions if any(r["function"] == f for r in rows)]
    if not selected:
        parser.error(f"Requested functions missing. See {csv_path} for available names.")
    data = {p: {} for p in ranks}
    for rank in ranks:
        for name in {r["function"] for r in rows if r["ranks"] == rank}:
            if name not in selected:
                continue
            group = [r for r in rows if r["ranks"] == rank and r["function"] == name]
            metrics = {}
            for key in ("ms_per_rank", "max_rank_ms", "us_per_call", "total_calls"):
                values = [r[key] for r in group if r[key] is not None]
                if values:
                    metrics[key] = statistics.median(values)
                    if key == "us_per_call":
                        metrics["min_us"], metrics["max_us"] = min(values), max(values)
            data[rank][name] = metrics

    title = f"{prefix.rstrip('_')}  |  {rows[0]['nodes']} node(s)  |  "
    fig = spread(data, ranks, selected, title)
    save_png_svg(fig, out / f"{prefix}max_rank_ms.png", dpi=170)
    plt.close(fig)
    for log, suffix in [(False, ""), (True, "_log")]:
        fig = call_times(data, ranks, selected, title, log)
        save_png_svg(fig, out / f"{prefix}us_per_call{suffix}.png", dpi=170)
        plt.close(fig)
    fig = call_counts(data, ranks, selected, title)
    save_png_svg(fig, out / f"{prefix}total_calls.png", dpi=170)
    plt.close(fig)
    if board_dir is not None:
        save_breakdowns(board_dir, rows, out, prefix)
    print(f"{len(files)} profiles -> {out}/{prefix}*.{{png,svg}}, {csv_path}")


if __name__ == "__main__":
    main()
