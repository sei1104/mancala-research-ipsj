"""Regenerate docs/miyabi-coverage.html from local one-node runs."""
import json
import re
import sys
from tempfile import NamedTemporaryFile
from collections import Counter
from pathlib import Path

docs = Path(__file__).resolve().parents[2] / "docs"
ranks = [1, 2, 4, 8, 16, 32, 64]
runs, maps = Counter(), Counter()
skipped = 0
boards = {(m, n) for m in range(2, 7) for n in range(1, 5)}
rules = {"mancala_basic": "Basic", "kalah": "Kalah"}
for mode, name in enumerate(["miyabi-i-c", "miyabi-c-profile"]):
    root = docs / "results" / name
    if not root.is_dir():
        raise FileNotFoundError(root)
    for path in root.glob("*/*/*.json"):
        try:
            data = json.loads(path.read_text())
            if data["status"] != "completed":
                continue
            env, board = data["environment"], data["board"]
            if env["node_count"] != 1 or env["rank_count"] not in ranks:
                continue
            size = board["pits"], board["stones"]
            if not all(type(v) is int and v > 0 for v in size):
                raise ValueError("invalid board")
            key = rules[board["rule"]], size, mode, env["rank_count"]
            runs[key] += 1
            boards.add(size)
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
            print(path, exc, file=sys.stderr)
            skipped += 1
    if mode:
        for path in root.glob("*/*/maps/*.map"):
            game, size = path.relative_to(root).parts[:2]
            match = re.fullmatch(r"(basic|mancala_basic|kalah)_(\d+)p(?:_.*)?\.map", path.name)
            if (not match or game not in rules or match[1] not in (game, rules[game].lower())
                    or not re.fullmatch(r"\d+-\d+", size)):
                continue
            try:
                if not path.is_file() or not path.stat().st_size:
                    continue
            except OSError:
                continue
            key = rules[game], tuple(map(int, size.split("-"))), mode, int(match[2])
            if key[3] in ranks:
                maps[key] += 1
                boards.add(key[1])

rows = []
for rule in rules.values():
    for size in sorted(boards):
        for mode in (0, 1):
            cells = []
            for rank in ranks:
                key = rule, size, mode, rank
                cells.append([runs[key], maps[key]])
            rows.append([rule, "(%d,%d)" % size, mode, cells])
template = Path(__file__).with_suffix(".html").read_text()
warning = f"読込エラーで除外したJSONが{skipped}件あります。次回の集計で再確認します。" if skipped else ""
template = template.replace("<!--WARNING-->", warning)
output = docs / "miyabi-coverage.html"
html = template.replace("/*DATA*/", json.dumps(rows))
if not output.exists() or output.read_text() != html:
    # Keep the previous page readable during refreshes.
    with NamedTemporaryFile("w", dir=docs, delete=False) as tmp:
        tmp.write(html)
    page = Path(tmp.name)
    page.chmod(0o644)
    page.replace(output)
print("Completed runs:", sum(runs.values()), "MAP files:", sum(maps.values()))
