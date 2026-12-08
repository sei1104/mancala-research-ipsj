# 基本マンカラの盤面遷移プログラム

```sh
c++ -std=c++17 -O2 src/basic_mancala.cpp -o /tmp/basic_mancala
/tmp/basic_mancala 2 1 1
```

引数は `m n k` の順。`m` は片側の pit 数、`n` は各 pit の初期石数、`k` は撒く回数の上限。撒き方と手番更新は [ルール](rules.md) に従う。連続着手中の撒きも1回と数える。初手は先手の `p0` を選び、以降はその時点の手番側の pit を `p0` から順に調べ、最初に石が入っている pit を選ぶ。手番側に着手できる pit がなくなった時点で遷移を止める。

出力は1行目が初期盤面、2行目が遷移後の盤面。各マスの石数を空白で区切る。各行で手番側の pit と store を先に、相手側の pit と store を後に並べる。手番交代時はこの2区画を入れ替える。`k=0` では同じ盤面が2行並ぶ。

動作照合には先行研究 `~/Documents/research/CGT/mancala` の `verification/python_reference/mancala_reference.py`（コミット `cbb9e02`）を使用した。参照実装の固定視点の盤面を、比較時に出力の視点へ並べ替えた。
