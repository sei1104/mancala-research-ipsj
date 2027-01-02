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

### 図の一括生成

Python 3 と Matplotlib を用意し、リポジトリのルートで実行する。

```sh
make figures
make figures EXPERIMENT=miyabi-i-c
make figures GAME=kalah
make figures EXPERIMENT=mc003 GAME=kalah
```

既定では `docs/results/`（`MANCALA_RESULTS_DIR` で変更可能）の全実験を対象にする。
`GAME` は `mancala_basic`、`kalah`、旧形式の `basic` から選ぶ。
実験ごとに JSON があれば全ゲームを再集計し、指定したゲームの図を
`figures/` 以下に再生成する。JSON がない場合も、旧 Markdown の全体図と
MAP の MPI 呼び出し図を生成できる。

全体図と盤面別図は、同じルールで計測設定が混在するときだけ
`metrics_true/` と `metrics_false/` に分ける。測定不足で省略した図は実行中に表示し、
作図エラーは最後に一覧表示して異常終了する。

### 個別の集計と作図
全図を PNG と SVG の2形式で保存する。以下では図のファイル名を PNG で代表して示す。

```sh
python3 src/analysis/collect_results.py --experiment trial01
python3 src/analysis/plot_results.py --experiment trial01 --game mancala_basic
```

`collect_results.py` は新旧のゲームをまとめて読み込み、ゲームとルールを区別して集計する。`plot_results.py` はゲーム指定を省略するとマンカラ・ベーシック（`--game mancala_basic`）を選び、図を `figures/mancala_basic/` に保存する。JSON の `board.game` と `board.rule` はともに `mancala_basic`。探索時の終局規則は固定で、`--end-rule` は使用できない。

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

出力先は `docs/results/<実験コード>/figures/mancala_basic/by_board/m<m>_n<n>.{png,svg}`。横軸は MPI ランク数、縦軸は探索の実行時間（秒、常用対数目盛り）。点は中央値、誤差棒は最小値から最大値までの範囲を表す。

対象は選択した実験で1ノードで完走した `mancala_basic_ygm` の JSON 記録（局面一覧出力なし）。同じ盤面・並列数の記録はコミットをまたいで集計する。

各作図スクリプトは通常の出力に加え、縦軸を対数にした `_log` 版を同じ形式で保存する。元の図がすでに対数なら同じ内容を保存する。速度向上率の単独図と MPI 関数別の対数版は底2、その他は原則として底10を使う。対数軸には正の値だけを表示する。MPI 関数別の `_percent_log.png` は関数ごとの構成比を横並びの棒で示す。棒の上端を縦軸の百分率で読む。

盤面指定なしの `python3 src/analysis/plot_results.py --experiment trial01` は、測定済みの盤面とランク数から到達局面数、速度向上率、ノード数別の実行時間を作図する。比較条件が不足する図は省略する。

### カラハの作図

```sh
python3 src/analysis/plot_results.py --experiment mc003 --game kalah
python3 src/analysis/plot_results.py --experiment mc003 --game kalah --by-board
python3 src/analysis/plot_results.py --experiment mc003 --game kalah --board 2 1
```

出力先は `docs/results/<実験コード>/figures/kalah/`。完走した `kalah_ygm` の JSON のうち、局面一覧を出力していない実行を使う。1行目で以下の図を保存する。

- `states.png` と `states.svg` は横軸を片側の pit 数 m、縦軸を各 pit の初期石数 n とする到達局面数のヒートマップ。セルに実数を表示し、色の濃さは最大値に対する比の5乗根で調整する。未測定は灰色の「—」。PDF と対数版は出力しない。

速度向上率は単一・複数ノードとも図のタイトルにゲーム名を表示し、縦軸が線形の `speedup` と底2の対数の `speedup_log` を PNG・SVG で保存する。旧稿の差分パネルは両方とも線形のままとする。

- `speedup` は同一盤面の1ノード1ランクの探索時間中央値を各ランク数の中央値で割った値。1ランクとそれ以外の測定がある盤面を使う。
- `nodes` は同一盤面で複数のノード数を測定した場合の実行時間。1点が1実行を表す。

2行目は1ノードの全盤面、3行目は指定盤面の実行時間を `by_board/m<m>_n<n>.{png,svg}` に保存する。点は中央値、誤差棒は最小から最大までの範囲。比較条件が不足する図は生成をスキップする。以前の図は削除しない。

metrics の有無が混在する場合は `--metrics true` または `--metrics false` を指定する。マンカラ・ベーシック・カラハとも、同じ実験コード内の1ノード実行はホスト名を問わず盤面・ランク数ごとに集計する。速度向上率の基準となる1ランク実行と比較対象のホストが異なる場合もある。特定のホストに絞る場合だけ `--hostname mc003` のように指定する。複数ノードの実行にはこのホスト指定は適用されない。コミットや複数ノードの配置は区別しないため、条件を分ける場合は別の実験コードを使う。

### 旧基本マンカラの結果を参照する場合

旧データは `basic/` に残す。旧実装では自分の store に着地した場合だけ連続着手となるため、終局条件が同じでも現行の結果とは分けて扱う。

```sh
python3 src/analysis/plot_results.py --experiment dxlgpu --game basic --rule no_move_loses
python3 src/analysis/plot_results.py --experiment miyabi-i-c --game basic --rule empty_own_pits_wins --by-board
```

旧データの図は `no_move_loses` なら `figures/`、`empty_own_pits_wins` なら `figures/empty_own_pits_wins/` に保存する。

### 複数ノードの比較図

`plot_results.py` は選択した実験・ゲーム・ルールの中で、2ノード以上で完走した記録がある盤面だけに比較図を追加する。`--by-board` でも生成し、`--board M N` では指定盤面に限定する。旧形式の dxlgpu の例は以下のとおり。

```sh
python3 src/analysis/plot_results.py --experiment dxlgpu --game basic
```

各ゲームの図の保存先に `multi_node/m<M>_n<N>/` を作り、PNG・SVG を保存する。

- `elapsed` は総 MPI ランク数（底2の対数軸）と探索時間（対数軸）。系列はノード数ごとに分ける。
- `speedup` は同じ盤面の1ノード1ランクの探索時間中央値を各条件の中央値で割る。基準がない場合は省略する。
- `same_ranks` は同じ総ランク数で複数のノード数を測った場合の実行時間の棒グラフ。共通のランク数がなければ省略する。

点・棒は中央値、誤差棒は最小から最大まで。速度向上率の範囲は基準中央値を固定して求める。反復があれば各実測値も表示する。ホスト名・コミット・ノード内のランク配置は区別しない。旧記録ではビルド条件などが不明なため、性能差の原因を判断する前に元の実行条件を確認する。

### Linaro MAP の MPI 関数別統計

`docs/results/<実験コード>/<ゲーム>/<m>-<n>/maps/` 直下の `.map` をゲーム・盤面ごとにまとめて読み込む。各フォルダではノード数と MPI アプリケーションの引数をそろえる。MPI ランク数と反復回数は変えてよい。

```bash
python3 src/analysis/plot_mpi_calls.py --experiment miyabi-c-profile
python3 src/analysis/plot_mpi_calls.py --experiment miyabi-c-profile --game mancala_basic --board 4 3
```

1行目は全ゲーム・全盤面、2行目は指定した盤面だけを処理する。図はゲーム別のフォルダ直下に、集計表はその中の `csv/` に保存する。例えば `mancala_basic/4-4/maps/` から `figures/mancala_basic/basic-4-4_*.png` と `figures/mancala_basic/csv/basic-4-4_calls.csv` を生成する。個別指定の `FILE... --out DIR` では接頭辞を付けない。

各指標は実行ごとに計算し、同じランク数の反復の中央値を表示する。

- `max_rank_ms.png` は横軸をMPIランク数、縦軸を累積時間（ms）とし、ランク平均（緑の丸）と最大（青のひし形）の反復中央値の間を塗りつぶす。右端に最大ランク数での両値を表示する。縦軸の範囲は関数ごとに異なる。どのランクが最大か、待ち時間が原因かは判別できない。
- `us_per_call.png`（線形）と `us_per_call_log.png`（底2の対数）は、関数ごとに1回あたりの平均処理時間（µs）を表示する。各実行の全ランク累積時間を総呼び出し回数で割り、反復の中央値を点、最小値と最大値を誤差棒で示す。呼び出し0回は集計から除く。対数版では0の中央値と0に達する下側の誤差棒は表示しない。

- `total_calls.png` と `total_calls.svg` はランク数を行、MPI関数を列としたヒートマップ。各実行の全ランク合計呼び出し回数（`total_calls`）の反復中央値を表示し、列ごとの最大値を最も濃くする。欠測は「—」。ネットワーク上のメッセージ数とは異なる。

既定では MPI_Barrier、MPI_Allreduce、MPI_Isend、MPI_Issend、MPI_Irecv、MPI_Reduce を対象とする。`--functions` を指定すると上記の図を指定関数に絞る。

### Compute と MPI の内訳

実験指定での作図時に、盤面直下の JSON と `maps/` の MAP を使い、ゲーム別の図の保存先に次の2種類を出力する。

- `basic-4-4_breakdown_percent.png` はランク数別の100%積み上げ棒グラフ。MAP と同じノード数の対象 JSON を集計し、MAP がないランク数も含める。横軸の n は測定回数。
- `4-4-breakdown/basic-4-4_breakdown_16p.png` などはランク別の詳細図。

日本語フォントは Noto Sans CJK JP を使用する。個別の MAP ファイル指定では生成しない。

同じゲーム・盤面・ノード数・ランク数の完走記録で、metrics 有効、局面出力なしの JSON を使う。詳細図では MAP 名に PBS ジョブ ID がある場合はそのジョブに絞る。JSON と MAP の件数が一致し、全 MAP に6関数の記録がある条件で集計する。反復ごとの一対一対応は仮定しない。

- Compute は局面生成、符号化、重複判定、初期化、その他の各時間の中央値を合計し、初期化とその他はまとめて表示する。
- MPI は通信と同期の合計時間の中央値。棒の長さは共通の時間尺度で、左の割合の分母は Compute と MPI の合計（I/O を除く）。
- 凡例の割合は各棒を100%とする。MPI は Isend、Allreduce、Barrier、Irecv、Issend、Reduce のランク平均累積時間の中央値を6関数の合計で正規化する。これは表示用の推定配分であり、アプリ側の通信・同期待ちを各関数で直接測った結果ではない。`--functions` にかかわらずこの図は6関数固定。各棒は左から値の大きい順に1から番号を付け、右側に番号・項目名・割合を縦に並べる。

### Miyabi-C プロファイル HTML の更新

`docs/miyabi-c-profile.html` は集計値を埋め込んだ静的 HTML。単一ノードの実験を追加したら、対応する完走 JSON と MAP を配置し、リポジトリのルートで以下を実行する。

```bash
make figures
```

対象をこの実験に限定する場合は `make figures EXPERIMENT=miyabi-c-profile` を使う。`GAME` 指定時は全ゲームをまとめる HTML の更新を省く。全盤面の MPI 関数別の図と CSV を生成し、MAP と JSON を再集計してから、既存 HTML の集計データと件数を更新する。通信＋同期は実行ごとに合計してから反復の中央値を取る。
