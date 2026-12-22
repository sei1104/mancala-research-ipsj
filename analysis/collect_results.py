#!/usr/bin/env python3
"""Flatten results/runs/*/*/run.json and ranks.jsonl into one CSV table.

Usage:
    python3 analysis/collect_results.py
    python3 analysis/collect_results.py --results-root /path/to/results
"""
from __future__ import annotations

import argparse
import csv
import json
import statistics
from pathlib import Path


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


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--results-root",
        default=str(Path(__file__).resolve().parents[1] / "results"),
        help="results directory that contains runs/",
    )
    parser.add_argument(
        "--output",
        default="",
        help="output CSV path (default: <results-root>/derived/runs.csv)",
    )
    args = parser.parse_args()

    root = Path(args.results_root).resolve()
    runs_root = root / "runs"
    output = (Path(args.output).resolve() if args.output
              else root / "derived" / "runs.csv")

    rows: list[dict[str, object]] = []
    if runs_root.exists():
        for run_json in sorted(runs_root.glob("*/*/run.json")):
            record = json.loads(run_json.read_text(encoding="utf-8"))
            row: dict[str, object] = {
                "run_dir": str(run_json.parent.relative_to(root)),
                "has_layers": (run_json.parent / "layers.jsonl").exists(),
            }
            flatten(record, "", row)
            ranks = load_ranks(run_json.parent / "ranks.jsonl")
            row.update(summarize_ranks(ranks))
            rows.append(row)

    rows.sort(key=lambda row: (str(row.get("experiment_id", "")),
                               str(row.get("run_id", ""))))
    output.parent.mkdir(parents=True, exist_ok=True)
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
