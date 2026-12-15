# 引き継ぎ指示書: Lorica 契約オラクルテスト (PR #6) → Astra

作成: 2026-12-15 / 引き継ぎ先: Astra / 対象リポジトリ: LUDIARS/Lorica / ブランチ: `claude/contract-oracle-tests`

## 0. Astra へのお願い (最初に読む)

1. [LUDIARS/Lorica#6](https://github.com/LUDIARS/Lorica/pull/6) の見張りを引き継ぐ: CI 結果とレビューを確認し、
   付いたレビューには対応する (小さな指摘は修正して push、大きな設計変更はユーザーに相談)。
2. `memguard (gcc, g++)` の失敗はこのPRの原因ではない (3-2 参照)。このPRでは直さない。
3. 承認とマージはユーザー本人が行う。Astra は承認もマージもしない。
4. 作業前に必ず `AGENTS.md` と `spec/feature/contracts.md` の `SPEC-LR-CONTRACT-ORACLE` 節を読む。
   テスト実行はリポジトリ方針どおり、実行したもの・しなかったものを記録する。
5. マージされたらこの引き継ぎ書の役目は終わり。必要なら削除するか、`spec/tasks/2026-12-13-contract-oracle.md` に結果を追記する。

## 1. 現在の状態 (2026-12-15 時点)

| 項目 | 状態 |
| --- | --- |
| 未コミット差分 | なし (この引き継ぎ書を追加したコミット以外、作業中のものは無い。stash なし) |
| リモートとの差 | なし (すべて push 済み) |
| PR | [LUDIARS/Lorica#6](https://github.com/LUDIARS/Lorica/pull/6) — open、未マージ、レビュー待ち |
| レビュー | 0 件 (レビューコメントも 0 件) |
| CI (`5122ac4`) | 11 ジョブ中 10 成功。`memguard (gcc, g++)` のみ失敗 (このPRとは無関係、後述) |

コミット:

- `9f5589c` test(contracts): Lorica の境界 API に契約を被せてテストのオラクルにする
- `5122ac4` fix(tests): サニタイザ付き GCC でオラクルテストがビルド・実行できるようにする
- (この引き継ぎ書を追加するコミット)

## 2. このPRでやったこと

既存の契約オーバーレイ (`LORICA_CONTRACT`, `include/lorica/contract_overlay.hpp`) を使い、
Lorica 自身の API の契約を一度だけ書いて、テストの正解判定 (オラクル) にした。
仕様 ID は `SPEC-LR-CONTRACT-ORACLE` (`spec/feature/contracts.md` に節を追加)。

- 本体実装: 全ケースで契約を満たすことを `test()` で判定し、さらに `enforce` 下で
  オーバーレイ経由で呼ぶ (違反すれば abort)。
- ミュータント: わざと壊した実装に同じ契約を被せ、欠陥を表す条件で拒否されることを確認
  (C++17 側 12 種、C++20 側 12 種)。

### ファイル

| ファイル | 内容 |
| --- | --- |
| `tests/oracle/boundary_contracts.hpp` | C++17: `checked_add` / `checked_multiply` / `contains_range` / `byte_view` / `input_budget` の契約 |
| `tests/oracle/checked_contracts.hpp` | C++20: `checked_*` / `saturating_*` (全8幅)、`narrow`、`saturate_cast`、`byte_reader`、`copy_string` / `append_string` の契約 |
| `tests/oracle/oracle_harness.hpp` | `holds` (成立) / `catches` (欠陥検出) / `refuses` (事前条件で拒否) |
| `tests/contracts_oracle_boundary.cpp` | C++17/23 のテスト本体とミュータント |
| `tests/contracts_oracle_checked.cpp` | C++20/23 のテスト本体とミュータント |
| `CMakeLists.txt` | CTest 登録 (下記 4 本) |
| `spec/feature/contracts.md`, `spec/test/verification.md`, `spec/domains/{contract-verification,runtime-contracts}.domain.json`, `praesidium.json`, `spec/tasks/2026-12-13-contract-oracle.md` | 仕様・検証計画・ドメイン・解析設定・タスク記録 |

CTest 名: `lorica.contracts.oracle_boundary`, `lorica.contracts.oracle_boundary.cxx23`,
`lorica.contracts.oracle_checked.cxx20`, `lorica.contracts.oracle_checked.cxx23`
(いずれも出力に "every contract held and every defect was caught" が必要)。

### 設計上の約束 (変更するときに守ること)

- 不正入力の拒否は **事後条件** で書く (「結果が出るのは、ちょうど○○のとき」)。
  事前条件は関数が確かめられない呼び出し側の義務だけ (例: 宣言サイズ ≤ 実体のサイズ)。
  リポジトリ方針「入力検証を契約にしない」(AGENTS.md / contracts.md) に従うため。
- 判定は実装と独立に書く: 128 ビットの正確値、256 進数での読み直し、要素ごとの比較。
- 条件メッセージは `namespace message` に 1 回だけ定義し、テストは同じオブジェクト
  (アドレス) で期待条件を指定する。**`inline constexpr` にしないこと** (下の 4 を参照)。
- ミュータント自体が未定義動作にならないようにする (符号付きオーバーフローは
  符号なしで計算してから戻す)。UBSan の CI ジョブで止まる。
- 関数ごとに `// @implements SPEC-LR-CONTRACT-ORACLE` 注記を付ける (リポジトリの慣習)。

## 3. 残作業

1. **レビュー対応**: レビューが付いたら対応する。現時点で依頼済みレビュアーはいない。
   必要ならレビュアーを指定する (人の判断)。
2. **`memguard (gcc, g++)` の失敗**: このPRの原因ではない。
   `src/memguard/diagnostic.c:24` の `(void)write(...)` が `-Werror=unused-result` で失敗しており、
   ベースの main (`8ca65b8`) でも同じエラーで失敗している
   ([job 140641109199](https://github.com/LUDIARS/Lorica/actions/runs/46038853804/job/140641109199))。
   PR #6 にはコメント済み。直すなら別PRで扱う (`write` の戻り値を受けて捨てる等)。
3. **マージ**: CI が上記以外グリーンになっているので、レビュー承認後に人がマージする。
   マージ判断はユーザー本人が行う (Claude は承認・マージしない)。

## 4. 経緯で知っておくべきこと

- 初回 CI で `linux sanitizers (address+undefined)` が失敗した。原因は 2 つで `5122ac4` で修正済み:
  - `-fsanitize=undefined` の GCC は、`inline` 変数のアドレスと `nullptr` の比較を定数式と
    見なさない。ミュータントを確かめる `static_assert` (overlay の `test()` 内の
    `failed != nullptr`) でビルドが止まった。メッセージを内部リンケージの
    `constexpr char[]` に変えて解消。
  - 加算ミュータント (`add_forgetting_negative`) の int32 で符号付きオーバーフロー (UB) が出ていた。
- 64 ビットの算術網羅は `__int128` が必要。MSVC には無いので、その部分は
  "not run" と表示して合格には数えない作り (MSVC の CI ジョブは成功している)。
- `format_into` は今回の対象外。
- 浅いクローン (`--depth 1`) で作業する場合、取得ルールが `main` だけになりブランチを追跡しない。
  `git config --add remote.origin.fetch +refs/heads/claude/contract-oracle-tests:refs/remotes/origin/claude/contract-oracle-tests`
  を足してから `git fetch` する。

## 5. 手元での確認手順

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLORICA_BUILD_TESTS=ON -DLORICA_BUILD_EXAMPLES=ON
```

```bash
cmake --build build
```

```bash
ctest --test-dir build -R oracle --output-on-failure
```

全体を回す場合は `ctest --test-dir build -j8 --output-on-failure`
(前回は Linux / GCC 13.3 で 145/145 合格)。

CI と同じサニタイザ構成を直接試す場合 (GCC):

```bash
g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -O3 -Iinclude -Itests -DLORICA_CONTRACT_EVALUATION_SEMANTIC=enforce -DLORICA_BUILDING_CONTRACTS tests/contracts_oracle_checked.cpp src/contract_violation.cpp -o oracle_checked && ./oracle_checked
```

## 6. PR の見張り

- 前任のセッション (「Lorica契約実装とテスト」) は引き継ぎ時に PR #6 の購読と定期再確認を止めた。
- 以後は Astra が PR #6 を見張る。CI の結果とレビューを確認し、マージまたはクローズされたら終了。
