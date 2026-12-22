# 結果の管理と取得項目

## 1. 方針

- 1回の探索実行を1つのディレクトリ `<experiment_id>/<run_id>/` に保存する。
- `run.json` を一次データの正とし、Markdown・CSV・図は生成物として扱う。
- 数値は基本単位で保存する。時間は秒、メモリと通信量はバイト、件数は整数。GB/GiB への変換は集計・作図時に行う。
- 失敗・時間切れ・無効な実行も後から同じ場所へ残せるよう `status` を持たせる。現時点のライターは完走時のみ `completed` を書き出す。
- 生データは手で書き換えない。`results/derived/` と `results/figures/` は再生成可能な出力とする。

## 2. ディレクトリ構成

```text
results/
  runs/
    <experiment_id>/
      <run_id>/
        run.json        # 実行条件・環境・来歴・集計結果・通信サマリ
        ranks.jsonl     # 1行=1ランクの性能・メモリ・通信
        layers.jsonl    # 1行=1 BFS層（YGM版、任意）
        artifacts.json  # 外部保存した成果物の一覧
  derived/
    runs.csv            # analysis/collect_results.py が生成
  figures/              # analysis/plot_results.py が生成
```

保存先は `MANCALA_SOURCE_DIR/results` を既定とし、環境変数 `MANCALA_RESULTS_DIR` で変更できる。`experiment_id` は `MANCALA_EXPERIMENT_ID`（既定 `adhoc`）、`run_id` は `MANCALA_RUN_ID` で指定でき、省略時は UTC 時刻・PID・乱数から自動生成する。値に使えない文字は `_` に置換する。

書き込みは一時ディレクトリへ全ファイルを書いてからリネームする。同じ `run_id` のディレクトリが既にある場合は上書きせずエラーにする。

旧形式の `docs/results/**/*.md` は移行前のデータとして残す。

## 3. run.json のスキーマ（schema_version = 1）

### 共通・実行条件

| キー | 内容 |
| --- | --- |
| `schema_version` | スキーマ番号（現在 1） |
| `run_id`, `experiment_id`, `status` | 実行識別子、実験識別子、状態 |
| `started_at`, `ended_at` | UTC の開始・終了時刻 |
| `program` | 実行ファイル名 |
| `board` | `pits` (`m`), `stones` (`n`), `game`, `rule`, `rule_suffix` |
| `output` | `dump_states`, `metrics` |
| `measurement` | `elapsed_scope`（計測区間の説明）、`timing_clock`（計測時計） |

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
| `basic_mancala_bfs` | 引数処理前からBFS完了まで（出力を除く） | wall clock |
| `kalah_bfs` | 引数処理前からBFS完了まで（局面出力を除く） | `std::chrono::steady_clock` |
| `basic_mancala_ygm`, `kalah_ygm` | 初期化後のバリアから初期局面発見を含むBFS終了まで。ランク別時間の最大値。初期化と局面出力を除く | `MPI_Wtime` |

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

- `candidates_same_rank` などの宛先別候補数と発見要求数は `--metrics` 指定時のみ集計する（`kalah_ygm` は常時集計）。
- `candidates_*` は辺を生成した時点の件数（重複判定前）、`discovery_messages_*` は担当ランクが他ランクの場合に発見処理へ渡した件数（これも重複判定前）である。
- 同一ノード判定はランク番号の割り算ではなく、YGM の共有メモリグループ（`layout().is_local`）を使う。
- `ygm_isend_bytes` は YGM が MPI へ渡した送信バイト数であり、ノード内・ノード間の内訳や MPI の下位プロトコルのヘッダは含まない。ノード間の内訳はアプリ集計の宛先別件数と合わせて解釈する。

### files, results_root

`files` は同ディレクトリ内のファイル名、`results_root` は書き込み先ルート。

## 4. ranks.jsonl

1行が1ランクの JSON。項目は次のとおり。

- `rank`, `node_id`, `local_rank`, `hostname`
- `expanded_states`（担当した訪問済み局面数）, `peak_rss_bytes`
- `elapsed_seconds`（ランク別探索時間）, `layer_sync_seconds`
- `candidates_same_rank`, `candidates_same_node`, `candidates_other_node`
- `discovery_messages_same_node`, `discovery_messages_other_node`
- `ygm_async_count`, `ygm_rpc_count`, `ygm_route_count`
- `ygm_isend_count`, `ygm_isend_bytes`, `ygm_irecv_count`, `ygm_irecv_bytes`
- `ygm_iallreduce_count`
- `waitsome_isend_irecv_seconds`, `waitsome_iallreduce_seconds`

## 5. layers.jsonl

YGM 版が BFS 層ごとに1行出力する。`--metrics` の有無にかかわらず層の時間と同期時間を記録する。

| キー | 内容 |
| --- | --- |
| `depth` | BFS 層の深さ（初期層は 0） |
| `frontier` | その層で展開した局面数（全ランク合計） |
| `layer_seconds_max` | その層の展開から幅の Allreduce までを含む時間のランク最大値 |
| `expansion_seconds_max` | `layer_seconds - sync_seconds` のランク最大値 |
| `sync_seconds_max` | 層末のバリア＋幅の Allreduce 待ち時間のランク最大値 |
| `candidates_same_rank`, `candidates_same_node`, `candidates_other_node` | その層の宛先別候補数（全ランク合計） |

## 6. artifacts.json

外部保存した成果物の一覧。各要素は `type`, `path`, `description`。局面一覧（`--dump-states`）はディスクを消費するため、`results/` に置かず外部ストレージへ保存し、ここにパスと条件を記録する想定。現時点では出力パターンのみを記録する。

## 7. 集計と作図

```sh
python3 analysis/collect_results.py
# -> results/derived/runs.csv
```

`analysis/collect_results.py` は `results/runs/*/*/run.json` と `ranks.jsonl` を読み、ネストした項目を `_` 区切りに平坦化して1実行1行の CSV を出力する。ランク別の最小・最大・平均・中央値と偏り（最大/平均）も追加する。失敗や無効な実行も `status` 列で区別できるよう全件を対象にする。

比較用の汎用グラフ:

```sh
python3 analysis/plot_comparison.py --experiment <experiment_id> \
  --m 6 --n 3 --rule no_move_loses
# -> results/figures/comparison_performance.{pdf,png}
#    results/figures/comparison_communication.{pdf,png}
```

`plot_comparison.py` は `results/derived/runs.csv` を読み、条件ごとの中央値と反復の min–max を描く。左図は実行時間と基準実行（同じ描画に含まれる 1 ノード 1 ランク、なければ最小ランク）に対する速度向上率、右図は宛先別候補数（同一ランク・同一ノード別ランク・別ノード）と YGM の `isend` バイト数を示す。`--program`, `--game`, `--rule`, `--experiment`, `--m`, `--n`, `--hostname` で絞り込む。

`analysis/plot_results.py` は新形式の `run.json` と旧形式の `docs/results/**/*.md` の両方を読み、既存の論文用の図を `results/figures/` に出力する。

## 8. 現時点の制限

- 実行が異常終了した場合の `status` 更新や部分結果の保存は、起動ラッパーを追加するまで未実装。ライターは完走時のみ保存する。
- ノードペア別・ランクペア別の MPI 通信量と、MPI 集合通信の実測は未取得。現在はアプリ集計の宛先分類と YGM の送受信統計を使う。
- 環境情報の取得元は Linux 前提（`/proc/cpuinfo`）。
