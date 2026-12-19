# カラハの局面表示と到達局面列挙

リポジトリのルートでビルドして実行する。

```sh
make -j4
./build/bin/kalah 2 1
./build/bin/kalah_bfs 2 1
mpirun -n 2 ./build/bin/kalah_ygm 2 1
```

`m` は片側の pit 数、`n` は各 pit の初期石数。両方とも正の整数とし、石の総数は `2^32 - 1` 以下とする。両 store を空にして南側から始める。

`kalah` は初期局面と、合法手ごとの1手先の局面を表示する。`pit` は着手側の0始まりの番号。盤面の並びは常に南の pit、南の store、北の pit、北の store とする。終局では残石を回収した盤面と勝者（または `draw`）を表示する。

`kalah_bfs` は逐次探索、`kalah_ygm` は YGM と MPI による分散探索を行う。どちらも [カラハのルール](rules.md#3-カラハkalah) に従い、1回の着手を1辺とする。連続着手の途中の局面も含める。局面キーは両側の pit と store の石数および現在の手番で構成し、南北は固定する。終局は手番なしとして記録するため、同じ最終得点に達した終局を最後の着手者によらず1局面にまとめる。

YGM 版では局面キーのハッシュから担当ランクを求め、そのランクで重複を判定する。各 BFS 層の展開後に YGM のバリアで送信中の局面も処理し、次の層の局面数の全ランク合計が0なら終了する。基本マンカラ版と共通の YGM を `build/_deps/` に置く。

| 出力 | 定義 |
| --- | --- |
| `state_count` | 初期局面と終局を含む到達局面数 |
| `edges` / `duplicate_edges` | 合法な着手の総数 / 発見済み局面に到達した着手数 |
| `extra_turn_edges` | 終局せず、着手者が続けて指す着手数 |
| `terminal_states` | 到達した終局の局面数 |
| `south_wins` / `north_wins` / `draws` | 終局の局面数を残石回収後の勝敗で分類した値 |
| `bfs_depth` | 初期局面を深さ0とした最短手数の最大値 |
| `elapsed_seconds` | 逐次版は引数処理開始から探索完了まで。YGM 版は初期化後から全ランクの探索完了までの最大経過時間。どちらも局面一覧の出力時間を除く |

`(m,n)=(2,1)` では、到達8局面、8辺、深さ3になる。終局は南勝ちと北勝ちが1局面ずつ。

探索が完了すると、`docs/results/1node/1rank/m2_n1_kalah.md` のようにノード数・総ランク数別のファイルへ、集計値・ランク数・ピークメモリを追記する。保存項目の定義は[実行結果の保存](search.md#実行結果の保存)を参照。

## 到達局面集合の比較

検証時は両版に `--dump-states PREFIX` を指定する。逐次版は `PREFIX.txt`、YGM 版はランク別に `PREFIX.rank0.txt` などに出力する。各行の先頭は手番（南が0、北が1、終局が2）で、後ろに盤面の石数が続く。

```sh
dump_dir=$(mktemp -d)
./build/bin/kalah_bfs 2 1 --dump-states "$dump_dir/cpu"
mpirun -n 2 ./build/bin/kalah_ygm 2 1 --dump-states "$dump_dir/ygm"
sort "$dump_dir/cpu.txt" > "$dump_dir/cpu.sorted"
sort "$dump_dir"/ygm.rank*.txt > "$dump_dir/ygm.sorted"
diff -u "$dump_dir/cpu.sorted" "$dump_dir/ygm.sorted"
```
