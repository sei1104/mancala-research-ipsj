# 基本マンカラの到達局面列挙

## 実行方法

POSIX 環境で、リポジトリのルートから C++17 対応のコンパイラで逐次 BFS をビルドする。

```sh
c++ -std=c++17 -O3 -DNDEBUG src/basic_mancala_bfs.cpp -o /tmp/basic_mancala_bfs
/tmp/basic_mancala_bfs 2 1 --end-rule no_move_loses
/tmp/basic_mancala_bfs 2 1 --end-rule empty_own_pits_wins
```

位置引数の `m` は片側の pit 数、`n` は各 pit の初期石数で、どちらも正の整数とする。
両 store は空で、南側から着手する。`--end-rule` の既定値は `no_move_loses`。
石数は両側の合計で `2^32 - 1` 以下とする。探索に必要なメモリは実際に到達した局面数に依存する。

標準出力には探索終了後に次の3項目を出す。

| 項目 | 定義 |
| --- | --- |
| `state_count` | 初期局面と終局を含む、重複を除いた到達局面数 |
| `bfs_depth` | 初期局面を深さ0として、各到達局面への最短経路の辺数の最大値 |
| `elapsed_seconds` | プログラム開始時と BFS 完了時に取得した Unix 時刻の差（秒）。引数処理と探索データの初期化を含み、結果の入出力より前に計測を終える |

BFS は訪問済み集合のサイズを状態数に使い、次の層が存在する場合に深さを1増やす。
Unix 時刻は `CLOCK_REALTIME` で開始時と終了時の2回だけ取得する。
探索中の局面はメモリ上で管理し、終了時に3項目の集計だけを標準出力へ出す。

先行 Python 参照実装の着手処理と照合した `(m,n)=(2,1)` の結果は次のとおり。

| 終局規則 | 状態数 | BFS の深さ |
| --- | ---: | ---: |
| `no_move_loses` | 19 | 6 |
| `empty_own_pits_wins` | 14 | 5 |

## 局面と遷移の定義

局面の同一性は、固定した南北の座標での全 pit・両 store の石数と手番側で判定する。
盤面の全セルを保存することで、store への配分だけが異なる局面も区別できる。
遷移は [基本マンカラのルール](rules.md) 第2節に従い、両 store を含む経路に石を1個ずつ撒く。
1回の撒き操作を1辺とし、連続着手の途中局面も含める。

`no_move_loses` では着地先で次の手番を決め、その手番側に合法手がない局面を終局とする。
`empty_own_pits_wins` では撒いた直後に自分の pit が空なら、手番欄に着手側を保持して終局を記録する。
この表現では、どちらの規則でも終局の手番欄が指す側の pit はすべて空であり、終局から後続局面は生成されない。

## 先行実装との対応

先行リポジトリ `~/Documents/research/CGT/mancala` のコミット `cbb9e02ea91b9f01369c0a30d1622c313c09a3ca`
にある `src/ygm/basic_bfs_ygm.cpp`、`src/ALGORITHM.md`、`docs/graph_semantics.md` を参照した。
局面集合の照合には、同じコミットの `verification/python_reference/mancala_reference.py` の
固定座標の盤面、合法手、単一着手を使った。
先行 YGM 版の状態数は手番側を基準に正規化した pit 列を数え、
`empty_own_pits_wins` の即勝利は終局への辺として別集計する。比較時は局面の表現と終局の集計対象をそろえる。
