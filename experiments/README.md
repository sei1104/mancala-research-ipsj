# Experiments

実験条件と実行スクリプトを置く。条件ごとに `experiment_id` を決め、実行時に
`MANCALA_EXPERIMENT_ID` を設定すると `results/runs/<experiment_id>/` に結果がまとまる。

例:

```sh
MANCALA_EXPERIMENT_ID=scaling-nml-6_3 \
  mpirun -n 8 ./build/bin/basic_mancala_ygm 6 3 --metrics
```

結果の保存形式と計測定義は [docs/results_management.md](../docs/results_management.md) を参照。
