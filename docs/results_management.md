# 結果の管理と取得項目

## 1. 保存先

探索が完走すると次の形式で1実行につき1ファイルを保存する。Markdown要約は生成しない。

```text
docs/results/<実験コード>/
  mancala_basic/2-1/2026-12-23_14-30-15.json
  kalah/5-4/2026-12-23_15-12-02.json
  derived/runs.json
  derived/runs.csv
  figures/mancala_basic/by_board/
  figures/kalah/by_board/
```

探索、集計、作図のすべてで同じ `--experiment NAME` を指定する。NAME はホスト名とは独立した任意のフォルダ名。省略すると `default` を使う。`.`、`..`、先頭がハイフンの名前、パス区切りを含む名前は使えない。探索時に保存先を作成する。集計と作図は選択した実験だけを読み、存在しない名前を指定すると停止する。

```sh
mpirun -n 2 build/bin/mancala_basic_ygm 2 1 --metrics --experiment trial01
mpirun -n 2 build/bin/kalah_ygm 2 1 --metrics --experiment trial01
python3 src/analysis/collect_results.py --experiment trial01
python3 src/analysis/plot_results.py --experiment trial01 --by-board
python3 src/analysis/plot_results.py --experiment trial01 --game kalah --by-board
```

逐次版の `mancala_basic_bfs` と `kalah_bfs` でも `--experiment NAME` を指定できる。環境変数 `MANCALA_RESULTS_DIR` は実験フォルダの親を変更する。Python では `--results-root` が環境変数より優先される。たとえば `--results-root /work/results --experiment trial01` なら対象は `/work/results/trial01/` になる。

移行時は既存の記録を `dxlgpu`、`mc003`、`sei-archlaptop`、`miyabi` に分けた。旧 Markdown のホスト名がない3件は元の配置に従い dxlgpu に残し、作図から除外した。移行前の混合集計は `legacy-mixed/derived/` に保管した。元 JSON の `results_root` は実行時の記録のまま保持している。移行後のファイルは各実験の集計表の `source` を実験フォルダからの相対パスとして参照する。

ゲーム名の下の `m-n` は片側の穴数と各穴の初期石数。ファイル名は実行開始日時（日本時間）で、同じ秒に開始した場合は `_1`, `_2` と連番を付ける。既存の結果は上書きしない。時間は秒、メモリと通信量はバイトで保存する。

## 2. 実行ごとの JSON

### 共通・実行条件

| キー | 内容 |
| --- | --- |
| `schema_version` | スキーマ番号（現在 2） |
| `status` | 完走時は `completed` |
| `started_at`, `ended_at` | 日本時間の開始・終了時刻 |
| `program` | 実行ファイル名 |
| `board` | `pits` (`m`), `stones` (`n`), `game`, `rule`, `rule_suffix` |
| `output` | `dump_states`, `metrics` |
| `measurement` | `elapsed_scope`（計測区間の説明）、`timing_clock`（計測時計） |

`mpirun -n 2 build/bin/kalah_ygm 2 1 --metrics` のように指定すると、マンカラ・ベーシックの YGM 版と同様に、ランク0が各層の深さと幅を、各ランクが展開数・宛先別候補数・同期時間を標準エラーに出力する。`--dump-states PREFIX` と併用できる。省略時も JSON の探索統計は保存される。

### provenance

| キー | 内容 |
| --- | --- |
| `git_commit` | CMake 設定時の Git HEAD |
| `git_dirty` | CMake 設定時に未コミット変更があったか |
| `build_type` | CMAKE_BUILD_TYPE |
| `compiler_id`, `compiler_version` | C++ コンパイラ |

### environment

| キー | 内容 |
| --- | --- |
| `node_count`, `rank_count` | 実行に使われたノード数・総 MPI ランク数 |
| `ranks_per_node` | ノードごとのランク数（`node_hostnames` と同じ順） |
| `node_hostnames` | 実測ノード名（ドメイン接尾辞 `dxplactlab.com` は除く） |
| `rank_hostnames` | グローバルランク順のホスト名 |
| `os_system`, `os_release`, `os_machine` | uname の情報 |
| `cpu_model` | `/proc/cpuinfo` から取得した CPU 名 |
| `mpi_version` | `MPI_Get_library_version` の文字列（非MPI版は null） |
| `ygm_version` | リンクした YGM のバージョン（非YGM版は null） |

### launch

| キー | 内容 |
| --- | --- |
| `command` | 実行時の引数を連結したコマンド文字列 |
| `scheduler`, `job_id` | 環境変数 `PJM_JOBID` / `PBS_JOBID` / `SLURM_JOB_ID` から判定 |
| `threads_per_rank` | `OMP_NUM_THREADS`（未設定は `"1"`） |
| `cpu_binding` | `MANCALA_CPU_BINDING`（未設定は null） |

### result

探索ごとの集計値。共通項目は `state_count`, `edges`, `duplicate_edges`, `extra_turn_edges`, `terminal_states`, `bfs_depth`, `elapsed_seconds`。Kalah では `south_wins`, `north_wins`, `draws` も含む。

`elapsed_scope` の定義はプログラムごとに次を記録する。

| プログラム | 計測区間 | 時計 |
| --- | --- | --- |
| `mancala_basic_bfs` | 引数処理前からBFS完了まで（出力を除く） | wall clock |
| `kalah_bfs` | 引数処理前からBFS完了まで（局面出力を除く） | `std::chrono::steady_clock` |
| `mancala_basic_ygm`, `kalah_ygm` | 初期化後のバリアから初期局面発見を含むBFS終了まで。ランク別時間の最大値。初期化と局面出力を除く | `MPI_Wtime` |

### memory

| キー | 内容 |
| --- | --- |
| `max_rank_peak_rss_bytes` | ランク別ピーク RSS の最大値 |
| `sum_rank_peak_rss_bytes` | ランク別ピーク RSS の合計 |

### communication

アプリ集計と YGM 集計を分けて保存する。

| キー | 定義 |
| --- | --- |
| `candidates_same_rank` | 担当ランクが自分と同じ後続候補数 |
| `candidates_same_node` | 同じノード内の別ランクが担当する後続候補数 |
| `candidates_other_node` | 別ノードのランクが担当する後続候補数 |
| `discovery_messages_same_node` | 同じノード内の別ランクへ発見要求を出した回数（重複判定前を含む） |
| `discovery_messages_other_node` | 別ノードのランクへ発見要求を出した回数（重複判定前を含む） |
| `ygm_async_count` | YGM `async` の呼び出し回数 |
| `ygm_rpc_count` | YGM RPC 実行回数 |
| `ygm_route_count` | YGM のルーティング回数 |
| `ygm_isend_count`, `ygm_isend_bytes` | YGM が発行した MPI Isend の件数とバイト数 |
| `ygm_irecv_count`, `ygm_irecv_bytes` | YGM が発行した MPI Irecv の件数とバイト数 |
| `ygm_iallreduce_count` | YGM の非同期 Allreduce 回数 |
| `layer_sync_seconds_max` | ランク別 `layer_sync_seconds` の最大値 |
| `waitsome_isend_irecv_seconds_max` | YGM の送受信待ち時間の最大値 |
| `waitsome_iallreduce_seconds_max` | YGM の Allreduce 待ち時間の最大値 |

補足:

- `candidates_same_rank` などの宛先別候補数と発見要求数は両YGM版で常時集計する。マンカラ・ベーシックの `--metrics` は進捗などのログ出力を追加する。
- `candidates_*` は辺を生成した時点の件数（重複判定前）、`discovery_messages_*` は担当ランクが他ランクの場合に発見処理へ渡した件数（これも重複判定前）である。
- 同一ノード判定はランク番号の割り算ではなく、YGM の共有メモリグループ（`layout().is_local`）を使う。
- `ygm_isend_bytes` は YGM が MPI へ渡した送信バイト数であり、ノード内・ノード間の内訳や MPI の下位プロトコルのヘッダは含まない。ノード間の内訳はアプリ集計の宛先別件数と合わせて解釈する。

### 時間内訳と負荷の偏り

- `execution_time_breakdown` はランク平均の秒数。探索時間を後続生成、符号化、重複判定、通信、同期、その他に分ける。初期化（YGM通信環境の構築後から探索開始まで）と局面出力は探索時間の外で計測し、JSON保存時間は含めない。
- `communication_overhead.overhead_percent` は全ランクの通信・同期時間の合計を全ランクの探索時間の合計で割った百分率。通信は同一ランク宛てを含む発見要求の処理時間。同期は初期局面登録後のバリアと各層のバリア・幅の集約を含む。いずれも内部の訪問コールバックで計測した重複判定時間を除く。同期には負荷の偏りによる待ちも含む。YGMの待ち時間統計を重ねて加算しない。
- `load_imbalance` は展開数の最小・最大・平均と最大÷平均。ピークRSSの合計は各ランクのピーク時刻が異なり得る。
- 詳細計測の時計呼び出しも実行時間に影響するため、同じ計測条件で比較する。

## 3. ranks 配列

逐次版の時間内訳と通信オーバーヘッドは `null`。ランクごとに次の値を記録する。

- `execution_time_breakdown`（各ランクの処理時間）
- `rank`, `node_id`, `local_rank`, `hostname`
- `expanded_states`（担当した訪問済み局面数）, `peak_rss_bytes`
- `elapsed_seconds`（ランク別探索時間）, `layer_sync_seconds`
- `candidates_same_rank`, `candidates_same_node`, `candidates_other_node`
- `discovery_messages_same_node`, `discovery_messages_other_node`
- `ygm_async_count`, `ygm_rpc_count`, `ygm_route_count`
- `ygm_isend_count`, `ygm_isend_bytes`, `ygm_irecv_count`, `ygm_irecv_bytes`
- `ygm_iallreduce_count`
- `waitsome_isend_irecv_seconds`, `waitsome_iallreduce_seconds`

## 4. layers 配列

YGM 版が BFS 層ごとに1要素出力する。`--metrics` の有無にかかわらず層の時間と同期時間を記録する。

| キー | 内容 |
| --- | --- |
| `depth` | BFS 層の深さ（初期層は 0） |
| `frontier` | その層で展開した局面数（全ランク合計） |
| `layer_seconds_max` | その層の展開から幅の Allreduce までを含む時間のランク最大値 |
| `expansion_seconds_max` | `layer_seconds - sync_seconds` のランク最大値 |
| `sync_seconds_max` | 層末のバリア＋幅の Allreduce 待ち時間のランク最大値 |
| `candidates_same_rank`, `candidates_same_node`, `candidates_other_node` | その層の宛先別候補数（全ランク合計） |

## 5. artifacts 配列

外部保存した成果物の一覧。各要素は `type`, `path`, `description`。局面一覧（`--dump-states`）はディスクを消費するため、`docs/results/` に置かず外部ストレージへ保存し、ここにパスと条件を記録する想定。現時点では出力パターンのみを記録する。

## 6. 集計と作図

```sh
python3 src/analysis/collect_results.py --experiment trial01
python3 src/analysis/plot_comparison.py --experiment trial01 --m 2 --n 1 --game mancala_basic
```

`collect_results.py` は新旧のゲームをまとめて読み込み、ゲームとルールを区別して集計する。両作図スクリプトは引数を省略するとマンカラ・ベーシック（`--game mancala_basic`）を選び、図を `figures/mancala_basic/` に保存する。JSON の `board.game` と `board.rule` はともに `mancala_basic`。探索時の終局規則は固定で、`--end-rule` は使用できない。

集計時は `--results-root` で入力先を指定できる。旧形式の `runs/*/*/run.json` と隣接する `ranks.jsonl` も読み込む。元データは変更しない。

- `derived/runs.csv` は元ファイルの相対パス、実行条件、計測値、ランク別統計を1実行1行で記録する。
- `derived/runs.json` は条件別の比較表。実行プログラム、盤面、ルールセット、スキーマ、ビルド、CPU・OS・MPI・YGM、スレッド数、CPU割り当て設定、出力設定、計測範囲が一致する完走データのうち探索時間が正のものを使う。ホスト名は条件に含めない。未コミット変更の中身が異なる実験は保存先を分ける。
- ノード数・ランク数・ノードごとの配置別に探索時間の中央値、最小、最大と元ファイル一覧を保存する。基準は同条件の1ノード1ランク。速度向上率は基準中央値÷対象中央値、並列効率は速度向上率÷総ランク数×100。CSVにも各実行が属する群の値を載せる。基準がない場合はJSONでは `null`、CSVでは空欄とする。

## 7. 現時点の制限

- 実行が異常終了した場合の `status` 更新や部分結果の保存は、起動ラッパーを追加するまで未実装。ライターは完走時のみ保存する。
- ノードペア別・ランクペア別の MPI 通信量と、MPI 集合通信の実測は未取得。現在はアプリ集計の宛先分類と YGM の送受信統計を使う。
- 環境情報の取得元は Linux 前提（`/proc/cpuinfo`）。

### 盤面サイズごとの実行時間の作図

リポジトリのルートで次のコマンドを実行する。上段は測定済みの全盤面、下段は (m, n) = (2, 1) のみを出力する。

```sh
python3 src/analysis/plot_results.py --experiment trial01 --by-board
python3 src/analysis/plot_results.py --experiment trial01 --board 2 1
```

出力先は `docs/results/<実験コード>/figures/mancala_basic/by_board/m<m>_n<n>.{pdf,png}`。横軸は MPI ランク数、縦軸は探索の実行時間（秒）。点は中央値、誤差棒は最小値から最大値までの範囲を表す。

対象は選択した実験で1ノードで完走した `mancala_basic_ygm` の JSON 記録（局面一覧出力なし）。同じ盤面・並列数の記録はコミットをまたいで集計する。

盤面指定なしの `python3 src/analysis/plot_results.py --experiment trial01` は、測定済みの盤面とランク数から到達局面数、メモリ使用量、速度向上率、ノード数別の実行時間を作図する。比較条件が不足する図は省略する。

### カラハの作図

```sh
python3 src/analysis/plot_results.py --experiment mc003 --game kalah
python3 src/analysis/plot_results.py --experiment mc003 --game kalah --by-board
python3 src/analysis/plot_results.py --experiment mc003 --game kalah --board 2 1
```

出力先は `docs/results/<実験コード>/figures/kalah/`。完走した `kalah_ygm` の JSON のうち、局面一覧を出力していない実行を使う。1行目で以下の図を PDF と PNG に保存する。

- `states` は初期石数別の到達局面数。
- `memory` は1ノードでのランク別ピーク RSS の最大値（GB）の中央値。
- `speedup` は同一盤面の1ノード1ランクの探索時間中央値を各ランク数の中央値で割った値。1ランクとそれ以外の測定がある盤面を使う。
- `nodes` は同一盤面で複数のノード数を測定した場合の実行時間。1点が1実行を表す。

2行目は1ノードの全盤面、3行目は指定盤面の実行時間を `by_board/m<m>_n<n>.{pdf,png}` に保存する。点は中央値、誤差棒は最小から最大までの範囲。比較条件が不足する図は生成をスキップする。以前の図は削除しない。

metrics の有無が混在する場合は `--metrics true` または `--metrics false` を指定する。マンカラ・ベーシック・カラハとも、同じ実験コード内の1ノード実行はホスト名を問わず盤面・ランク数ごとに集計する。速度向上率の基準となる1ランク実行と比較対象のホストが異なる場合もある。特定のホストに絞る場合だけ `--hostname mc003` のように指定する。複数ノードの実行にはこのホスト指定は適用されない。コミットや複数ノードの配置は区別しないため、条件を分ける場合は別の実験コードを使う。

集計済み CSV から性能・通信の比較図を作る場合は `python3 src/analysis/plot_comparison.py --experiment mc003 --game kalah --m 2 --n 1` を実行する。出力先は同じ `figures/kalah/`。

### 旧基本マンカラの結果を参照する場合

旧データは `basic/` に残す。旧実装では自分の store に着地した場合だけ連続着手となるため、終局条件が同じでも現行の結果とは分けて扱う。

```sh
python3 src/analysis/plot_results.py --experiment dxlgpu --game basic --rule no_move_loses
python3 src/analysis/plot_results.py --experiment miyabi-i-c --game basic --rule empty_own_pits_wins --by-board
```

旧データの図は `no_move_loses` なら `figures/`、`empty_own_pits_wins` なら `figures/empty_own_pits_wins/` に保存する。
