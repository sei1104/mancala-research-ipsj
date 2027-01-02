"""Regenerate all available figures without starting any searches."""
import argparse
import csv
import re
import subprocess
import sys
from contextlib import contextmanager
from pathlib import Path

import analyze_miyabi_maps
import update_miyabi_profile
from collect_results import (GAME_RULES, add_experiment_options,
                             experiment_root, game_settings, legacy_records, run_paths)


@contextmanager
def task(errors, label):
    print(f"[{label}]", flush=True)
    try:
        yield
    except Exception as exc:
        errors.append(f"{label}: {exc}")
        print(errors[-1], file=sys.stderr)


def generate(root, selected, errors):
    def run(script, *options):
        subprocess.run([sys.executable, "-B", Path(__file__).with_name(script),
                        "--results-root", root.parent, "--experiment", root.name,
                        *options], check=True)

    raw = next(run_paths(root), None) is not None
    table = root / "derived" / "runs.csv"
    if raw:
        run("collect_results.py")
    rows = []
    if raw and table.is_file():
        with table.open(encoding="utf-8", newline="") as stream:
            rows = [r for r in csv.DictReader(stream)
                    if r["status"] == "completed" and r["output_dump_states"] == "false"]
    legacy = [d for _, d in legacy_records(root) if d["dump_states"] == "false"]
    found = False
    mpi_ready = False
    mpi_failed = False
    for game, rules in GAME_RULES.items():
        if selected and game != selected:
            continue
        for rule in rules:
            program, _ = game_settings(game, rule)
            matches = [r for r in rows if (r["program"], r["board_game"], r["board_rule"])
                       == (program, game, rule)]
            modes = {r["output_metrics"] for r in matches}
            if game == "basic":
                modes.update(d["metrics"] for d in legacy
                             if (d["program"], d["rule"]) == (program, rule))
            for mode in sorted(modes):
                found = True
                options = ["--game", game, "--rule", rule, "--metrics", mode]
                if len(modes) > 1:
                    options.append("--split-metrics")
                label = f"{root.name}/{rule} metrics={mode}"
                with task(errors, label):
                    run("plot_results.py", *options)
                if raw and any(r["output_metrics"] == mode and r["environment_node_count"] == "1"
                               for r in matches):
                    with task(errors, label + " by-board"):
                        run("plot_results.py", *options, "--by-board", "--single-node-only")
                else:
                    print(f"Skipping {label} by-board: no single-node JSON runs")

        for directory in sorted((root / game).glob("*/maps")):
            board = directory.parent.name
            if re.fullmatch(r"[0-9]+-[0-9]+", board) and any(directory.glob("*.map")):
                found = True
                before = len(errors)
                with task(errors, f"{root.name}/{game}/{board} MPI"):
                    run("plot_mpi_calls.py", "--game", game, "--board", *board.split("-"))
                mpi_ready = True
                mpi_failed |= len(errors) != before

    if root == analyze_miyabi_maps.ROOT and not selected and mpi_ready and not mpi_failed:
        with task(errors, f"{root.name} HTML"):
            analyze_miyabi_maps.main()
            update_miyabi_profile.main()
    if not found:
        print(f"Skipping {root.name}: no matching completed YGM measurements or MAP profiles")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_experiment_options(parser)
    parser.set_defaults(experiment=None)
    parser.add_argument("--game", choices=GAME_RULES)
    args = parser.parse_args()
    if args.experiment is not None:
        roots = [experiment_root(parser, args)]
    else:
        if not args.results_root.is_dir():
            parser.error(f"Results directory not found: {args.results_root}")
        roots = sorted(p for p in args.results_root.resolve().iterdir()
                       if p.is_dir() and not p.name.startswith("."))
    errors = []
    for root in roots:
        with task(errors, root.name):
            generate(root, args.game, errors)
    if errors:
        sys.exit(f"{len(errors)} failures:\n" + "\n".join(errors))
    print(f"Finished processing {len(roots)} experiments.")


if __name__ == "__main__":
    main()
