# 実験の実行

同じビルドと出力条件で基準実行と比較対象を取得する。

```sh
export MANCALA_RESULTS_DIR="$PWD/results"
for ranks in 1 2; do
  mpirun -n "$ranks" ./build/bin/basic_mancala_ygm 2 1 --metrics
  mpirun -n "$ranks" ./build/bin/kalah_ygm 2 1
done
python3 analysis/collect_results.py
```

保存形式と計測定義は [結果の管理](../docs/results_management.md) を参照。
