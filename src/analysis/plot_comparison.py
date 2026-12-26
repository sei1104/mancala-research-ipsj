#!/usr/bin/env python3
"""Plot parallel performance and communication summaries from runs.csv.

Run src/analysis/collect_results.py first. Example:
    python3 src/analysis/collect_results.py
    python3 src/analysis/plot_comparison.py --m 5 --n 4

Filtering uses columns in docs/results/<experiment>/derived/runs.csv. Aggregation is the median
over repetitions; error bars show min-max when multiple runs exist.
"""
from __future__ import annotations

import argparse
import csv
from collect_results import add_experiment_options, condition, experiment_root
import statistics
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from plot_axes import rank_axis


def number(row: dict[str, str], key: str) -> float | None:
    value = row.get(key, "")
    if value == "":
        return None
    try:
        return float(value)
    except ValueError:
        return None


def median_range(values: list[float]) -> tuple[float, float, float]:
    return (statistics.median(values), min(values), max(values))


def group_rows(rows: list[dict[str, str]], key_fields: tuple[str, ...]):
    groups: dict[tuple[int, int], list[dict[str, str]]] = defaultdict(list)
    for row in rows:
        nodes = number(row, "environment_node_count")
        ranks = number(row, "environment_rank_count")
        if nodes is None or ranks is None:
            continue
        groups[int(nodes), int(ranks)].append(row)
    return groups


def matches(row: dict[str, str], args: argparse.Namespace) -> bool:
    if row.get("status", "completed") != "completed":
        return False
    filters = {
        "program": args.program,
        "board_game": args.game,
        "board_rule": args.rule,
        "output_dump_states": args.dump_states,
    }
    for column, expected in filters.items():
        if expected is not None and row.get(column, "") != expected:
            return False
    if args.m is not None and row.get("board_pits") != str(args.m):
        return False
    if args.n is not None and row.get("board_stones") != str(args.n):
        return False
    if args.hostname and args.hostname not in row.get(
            "environment_node_hostnames", ""):
        return False
    return True


def main() -> None:
    parser = argparse.ArgumentParser()
    add_experiment_options(parser)
    parser.add_argument("--program")
    parser.add_argument("--game", default="basic")
    parser.add_argument("--rule")
    parser.add_argument("--m", type=int, default=None)
    parser.add_argument("--n", type=int, default=None)
    parser.add_argument("--hostname", default=None)
    parser.add_argument("--dump-states", default="false")
    parser.add_argument("--output-prefix", default="comparison")
    args = parser.parse_args()

    kalah = args.game == "kalah"
    if args.program is None:
        args.program = "kalah_ygm" if kalah else "basic_mancala_ygm"
    if args.rule is None:
        args.rule = "kalah" if kalah else "no_move_loses"

    root = experiment_root(parser, args)
    table = root / "derived" / "runs.csv"
    if not table.exists():
        raise SystemExit(f"{table} not found; run src/analysis/collect_results.py first")
    with table.open(encoding="utf-8", newline="") as file:
        rows = [row for row in csv.DictReader(file) if matches(row, args)]
    if not rows:
        raise SystemExit("No runs matched the filters")

    if len({tuple(sorted(condition(row).items())) for row in rows}) > 1:
        raise SystemExit("Mixed comparison conditions. Narrow the filters or results root.")
    groups = group_rows(rows, ("environment_node_count", "environment_rank_count"))
    series: dict[tuple[int, int], dict[str, tuple[float, float, float]]] = {}
    for (nodes, ranks), group in sorted(groups.items()):
        metrics: dict[str, tuple[float, float, float]] = {}
        for column, name in (
            ("result_elapsed_seconds", "elapsed"),
            ("memory_max_rank_peak_rss_bytes", "memory"),
            ("communication_candidates_same_rank", "same_rank"),
            ("communication_candidates_same_node", "same_node"),
            ("communication_candidates_other_node", "other_node"),
            ("communication_ygm_isend_bytes", "isend_bytes"),
        ):
            values = [number(row, column) for row in group]
            values = [value for value in values if value is not None]
            if values:
                metrics[name] = median_range(values)
        series[nodes, ranks] = metrics

    baseline_key = None
    if (1, 1) in series and "elapsed" in series[1, 1]:
        baseline_key = (1, 1)
    baseline_elapsed = (series[baseline_key]["elapsed"][0]
                        if baseline_key is not None else None)

    colors = ["#0072B2", "#D55E00", "#008466", "#87489b", "#CC79A7", "#b58900"]
    markers = ["o", "s", "^", "D", "v", "P"]
    node_counts = sorted({nodes for nodes, _ in series})
    out_dir = root / "figures"
    if kalah:
        out_dir /= "kalah"
    if args.rule == "empty_own_pits_wins":
        out_dir /= args.rule
    out_dir.mkdir(parents=True, exist_ok=True)

    # Performance figure: elapsed time and speedup.
    fig, (ax_time, ax_speed) = plt.subplots(1, 2, figsize=(9.0, 3.4),
                                            layout="constrained")
    for index, nodes in enumerate(node_counts):
        keys = sorted(key for key in series if key[0] == nodes
                      and "elapsed" in series[key])
        if not keys:
            continue
        ranks = [key[1] for key in keys]
        elapsed = [series[key]["elapsed"][0] for key in keys]
        low = [elapsed[i] - series[key]["elapsed"][1] for i, key in enumerate(keys)]
        high = [series[key]["elapsed"][2] - elapsed[i]
                for i, key in enumerate(keys)]
        style = dict(color=colors[index % len(colors)],
                     marker=markers[index % len(markers)],
                     linewidth=1.6, label=f"{nodes} node(s)")
        ax_time.errorbar(ranks, elapsed, yerr=[low, high],
                         capsize=2.5, markersize=5, **style)
        if baseline_elapsed:
            speedup = [baseline_elapsed / value if value else float("nan")
                       for value in elapsed]
            speed_low = [abs(speedup[i] - baseline_elapsed / series[key]["elapsed"][2])
                         for i, key in enumerate(keys)]
            speed_high = [abs(baseline_elapsed / series[key]["elapsed"][1] - speedup[i])
                          for i, key in enumerate(keys)]
            ax_speed.errorbar(ranks, speedup, yerr=[speed_low, speed_high],
                              capsize=2.5, markersize=5, **style)
    ax_time.set(xlabel="MPI ranks", ylabel="Elapsed time (s)")
    ax_time.set_yscale("log")
    ax_time.grid(axis="y", alpha=0.25)
    ax_speed.set(xlabel="MPI ranks", ylabel="Speedup vs baseline")
    ax_speed.grid(axis="y", alpha=0.25)
    if baseline_key is not None:
        ax_speed.set_title(f"Baseline: {baseline_key[0]} node / "
                           f"{baseline_key[1]} rank(s)", fontsize=9)
    for ax in (ax_time, ax_speed):
        rank_axis(ax, [rank for _, rank in series])
        ax.spines[["top", "right"]].set_visible(False)
        ax.legend(frameon=False, fontsize=8)
    for ext in ("pdf", "png"):
        fig.savefig(out_dir / f"{args.output_prefix}_performance.{ext}", dpi=200)
    plt.close(fig)

    # Communication figure: destination breakdown and YGM Isend bytes.
    fig, (ax_candidates, ax_bytes) = plt.subplots(1, 2, figsize=(9.0, 3.4),
                                                  layout="constrained")
    keys = sorted(series)
    labels = [f"{nodes}n/{ranks}r" for nodes, ranks in keys]
    positions = list(range(len(keys)))
    same_rank = [series[key].get("same_rank", (0, 0, 0))[0] for key in keys]
    same_node = [series[key].get("same_node", (0, 0, 0))[0] for key in keys]
    other_node = [series[key].get("other_node", (0, 0, 0))[0] for key in keys]
    ax_candidates.bar(positions, same_rank, label="same rank",
                      color=colors[0])
    ax_candidates.bar(positions, same_node, bottom=same_rank,
                      label="same node, other rank", color=colors[1])
    bottom_node = [a + b for a, b in zip(same_rank, same_node)]
    ax_candidates.bar(positions, other_node, bottom=bottom_node,
                      label="other node", color=colors[2])
    ax_candidates.set_xticks(positions, labels)
    ax_candidates.set_ylabel("Candidate destinations (median)")
    ax_candidates.set_title("Candidate destination class", fontsize=10)
    ax_candidates.legend(frameon=False, fontsize=8)

    byte_values = [series[key].get("isend_bytes", (0, 0, 0)) for key in keys]
    medians = [value[0] for value in byte_values]
    low = [value[0] - value[1] for value in byte_values]
    high = [value[2] - value[0] for value in byte_values]
    ax_bytes.errorbar(positions, medians, yerr=[low, high], capsize=2.5,
                      color=colors[3], marker="o", linewidth=1.6)
    ax_bytes.set_xticks(positions, labels)
    ax_bytes.set_ylabel("YGM MPI Isend bytes (median)")
    ax_bytes.set_title("Communication volume per run", fontsize=10)
    ax_bytes.set_yscale("log")
    if any(value == 0 for value in medians):
        ax_bytes.set_yscale("linear")
    for ax in (ax_candidates, ax_bytes):
        ax.spines[["top", "right"]].set_visible(False)
        ax.grid(axis="y", alpha=0.25)
    for ext in ("pdf", "png"):
        fig.savefig(out_dir / f"{args.output_prefix}_communication.{ext}",
                    dpi=200)
    plt.close(fig)
    print(f"Wrote {out_dir}/{args.output_prefix}_performance.pdf/.png")
    print(f"Wrote {out_dir}/{args.output_prefix}_communication.pdf/.png")


if __name__ == "__main__":
    main()
