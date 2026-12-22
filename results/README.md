# Results

探索実行の結果は `runs/<experiment_id>/<run_id>/` に1実行1ディレクトリで保存する。
スキーマと計測定義は [docs/results_management.md](../docs/results_management.md) を参照。

- `runs/`: 一次データ（`run.json`, `ranks.jsonl`, `layers.jsonl`, `artifacts.json`）
- `derived/`: `python3 analysis/collect_results.py` が生成する集計表
- `figures/`: `analysis/plot_comparison.py` や `analysis/plot_results.py` が生成する図

旧形式の結果は `docs/results/` に移行前のデータとして残している。
