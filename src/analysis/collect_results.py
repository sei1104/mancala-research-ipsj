#!/usr/bin/env python3
"""Collect current and legacy runs into CSV and compare matching runs in JSON.

Usage:
    python3 src/analysis/collect_results.py
    python3 src/analysis/collect_results.py --experiment dxlgpu
"""
from __future__ import annotations

import argparse
import csv
import json
import statistics
import math
import os
import re
from collections import defaultdict
from pathlib import Path

DEFAULT_RESULTS_ROOT = Path(__file__).resolve().parents[2] / "docs" / "results"


def add_experiment_options(parser):
    parser.add_argument("--results-root", type=Path,
                        default=Path(os.environ.get("MANCALA_RESULTS_DIR") or DEFAULT_RESULTS_ROOT),
                        help="parent directory containing experiments")
    parser.add_argument("--experiment", default="default", metavar="NAME",
                        help="experiment directory name (default: default)")


def experiment_root(parser, args):
    name = args.experiment
    if not name or name in (".", "..") or name.startswith("-") or "/" in name or "\\" in name:
        parser.error("--experiment must be a single directory name")
    root = args.results_root.resolve() / name
    if not root.is_dir():
        parser.error(f"Experiment directory not found: {root}")
    return root


def flatten(value, prefix: str, row: dict[str, object]) -> None:
    if isinstance(value, dict):
        for key, child in value.items():
            name = f"{prefix}_{key}" if prefix else key
            flatten(child, name, row)
    elif isinstance(value, list):
        if all(not isinstance(item, (dict, list)) for item in value):
            row[prefix] = ";".join("" if item is None else str(item)
                                   for item in value)
        else:
            row[prefix] = json.dumps(value, ensure_ascii=False, separators=(",", ":"))
    elif value is None:
        row[prefix] = ""
    elif isinstance(value, bool):
        row[prefix] = "true" if value else "false"
    else:
        row[prefix] = value


def load_ranks(path: Path) -> list[dict[str, object]]:
    if not path.exists():
        return []
    ranks = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip():
            ranks.append(json.loads(line))
    return ranks


def summarize_ranks(ranks: list[dict[str, object]]) -> dict[str, object]:
    summary: dict[str, object] = {}
    if not ranks:
        return summary
    summary["ranks_observed"] = len(ranks)
    for field in ("elapsed_seconds", "expanded_states", "peak_rss_bytes",
                  "layer_sync_seconds"):
        values = [float(rank[field]) for rank in ranks if field in rank]
        if not values:
            continue
        summary[f"rank_{field}_min"] = min(values)
        summary[f"rank_{field}_max"] = max(values)
        summary[f"rank_{field}_mean"] = statistics.fmean(values)
        summary[f"rank_{field}_median"] = statistics.median(values)
        mean = statistics.fmean(values)
        summary[f"rank_{field}_imbalance"] = max(values) / mean if mean else ""
    return summary


GAME_RULES = {
    "mancala_basic": ("mancala_basic",),
    "kalah": ("kalah",),
    "basic": ("no_move_loses", "empty_own_pits_wins"),
}


def add_game_options(parser):
    parser.add_argument("--game", choices=GAME_RULES,
                        help="default: mancala_basic; basic selects legacy data")
    parser.add_argument("--rule", help="optional rule filter for legacy data")


def select_game(parser, args):
    if args.game is None:
        args.game = next((game for game, rules in GAME_RULES.items()
                          if args.rule in rules), "mancala_basic")
    rules = GAME_RULES[args.game]
    if args.rule is None:
        args.rule = rules[0]
    if args.rule not in rules:
        parser.error(f"Invalid rule for {args.game}: {args.rule}")
    return game_settings(args.game, args.rule)


def game_settings(game, rule):
    if game == "basic":
        return "basic_mancala_ygm", "" if rule == "no_move_loses" else rule
    return f"{game}_ygm", game


def legacy_records(root: Path):
    # Legacy Markdown records under docs/results.
    for path in sorted(root.rglob("*.md")):
        for block in re.findall(r"```ini\n(.*?)```", path.read_text(), re.S):
            d = dict(line.split("=", 1) for line in block.splitlines()
                     if "=" in line)
            if "hostname" in d and "max_rank_peak_rss_gb" in d:
                yield path, d


def run_paths(root: Path):
    yield from sorted((root / "runs").glob("*/*/run.json"))
    for game in GAME_RULES:
        yield from sorted((root / game).glob("*-*/*.json"))


def condition(row):
    # Node names and rank layout vary during scaling experiments.
    return {key: value for key, value in row.items()
            if key.startswith(("board_", "provenance_", "output_", "measurement_"))
            or key in ("schema_version", "program", "launch_threads_per_rank",
                       "launch_cpu_binding", "environment_cpu_model",
                       "environment_os_machine", "environment_os_system",
                       "environment_os_release", "environment_mpi_version",
                       "environment_ygm_version")}


def comparisons(rows):
    groups = defaultdict(lambda: defaultdict(list))
    for row in rows:
        elapsed = row.get("result_elapsed_seconds")
        ranks = row.get("environment_rank_count")
        nodes = row.get("environment_node_count")
        if (row.get("status") != "completed" or not ranks or not nodes
                or not elapsed or elapsed <= 0 or not math.isfinite(elapsed)):
            continue
        key = json.dumps(condition(row), sort_keys=True, ensure_ascii=False)
        layout = (nodes, ranks, row.get("environment_ranks_per_node", ""))
        groups[key][layout].append(row)

    for key, layouts in groups.items():
        baseline = [r for layout, runs in layouts.items()
                    if layout[:2] == (1, 1) for r in runs]
        ref = statistics.median(r["result_elapsed_seconds"] for r in baseline) if baseline else None
        for (nodes, ranks, placement), runs in sorted(layouts.items()):
            times = [r["result_elapsed_seconds"] for r in runs]
            elapsed = statistics.median(times)
            speedup = ref / elapsed if ref else None
            efficiency = 100 * speedup / ranks if ref else None
            for row in runs:
                row.update(baseline_seconds=ref, speedup=speedup,
                           parallel_efficiency_percent=efficiency)
            yield {
                "condition": json.loads(key),
                "nodes": nodes, "ranks": ranks,
                "ranks_per_node": [int(n) for n in placement.split(";") if n],
                "sources": [r["source"] for r in runs],
                "elapsed_seconds": {"median": elapsed, "min": min(times), "max": max(times)},
                "baseline": {"nodes": 1, "ranks": 1, "median_seconds": ref,
                             "sources": [r["source"] for r in baseline]} if baseline else None,
                "speedup": speedup, "parallel_efficiency_percent": efficiency,
            }


def main() -> None:
    parser = argparse.ArgumentParser()
    add_experiment_options(parser)
    parser.add_argument(
        "--output",
        default="",
        help="output CSV path (default: <results-root>/<experiment>/derived/runs.csv)",
    )
    args = parser.parse_args()

    root = experiment_root(parser, args)
    output = (Path(args.output).resolve() if args.output
              else root / "derived" / "runs.csv")

    rows: list[dict[str, object]] = []
    for path in run_paths(root):
        record = json.loads(path.read_text(encoding="utf-8"))
        ranks = record.pop("ranks", None)
        if ranks is None:
            ranks = load_ranks(path.parent / "ranks.jsonl")
        row = {"source": str(path.relative_to(root)),
               "run_dir": str(path.parent.relative_to(root)),
               "has_layers": bool(record.pop("layers", [])) or
                             (path.parent / "layers.jsonl").exists()}
        flatten(record, "", row)
        row.update(summarize_ranks(ranks))
        rows.append(row)

    output.parent.mkdir(parents=True, exist_ok=True)
    comparison = output.with_suffix(".json")
    if comparison == output:
        parser.error("--output must be a CSV path")
    comparison.write_text(json.dumps(list(comparisons(rows)), ensure_ascii=False,
                                     indent=2, allow_nan=False) + "\n", encoding="utf-8")
    if rows:
        fieldnames = sorted({key for row in rows for key in row})
        with output.open("w", encoding="utf-8", newline="") as out:
            writer = csv.DictWriter(out, fieldnames=fieldnames)
            writer.writeheader()
            writer.writerows(rows)
    else:
        output.write_text("", encoding="utf-8")
    print(f"Wrote {len(rows)} runs to {output}")


if __name__ == "__main__":
    main()
