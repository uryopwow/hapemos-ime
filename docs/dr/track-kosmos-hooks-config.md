# 詳細DR: track-kosmos-hooks-config — hapemos-ime の .devin/hooks.v1.json 追跡化

## 対象範囲

### in_scope

- `.devin/hooks.v1.json`（kosmos 生成の hook 設定）を git 追跡対象に
  追加する変更のみ

### out_of_scope

- hook の内容・コマンドの変更（現状生成物そのままを追跡するだけ）
- implementation_gate / deep_sync 等の hook 追加・削除の判断
- `.gitignore` や hook 管理機構自体の変更

## 参照文書

- `.devin/hooks.v1.json`（対象ファイル）
- `devin-baseline/tools/implementation_gate/core.py`
  DEFAULT_PROTECTED_PATTERNS / DEFAULT_COVERAGE_EXEMPT_PATTERNS

## 設計判断

### 採用

- 追跡対象にする。Hapemos repo では既に追跡済み（同一運用で揃える）。
  hook 構成の変遷を履歴として残す
- ローカル絶対パス（`I:/Programming/kosmos/...`）を含む点は、
  本 repo が単一マシン運用であることと過去の前例（gate bootstrap が
  絶対パス入り hook 設定を追跡）から許容と判断

### 却下

- untracked 維持: hook 構成の変更が履歴に残らず、Hapemos との
  運用非対称が残る

## 既存ルールとの整合

- `.devin/hooks.v1.json` は devin-baseline DEFAULT_PROTECTED_PATTERNS の
  protected 対象であり、コミットには approved gate が必須。
  gate 未承認状態で `--staged` FAIL を実測確認済み。本 gate で
  その要件を満たす
- hook 実体（kosmos_order_hook.py pre-tool）が implementation_gate の
  protected-edit block を担うことは本セッションで実証済み

## DR確認項目

- 追跡対象にしてよいか（ローカル絶対パス入り生成ファイルの
  repo 混入を許容するか）
- hook 設定を追跡化した場合も enforcement は commit-msg / pre-push
  フックで別途機能するため、追跡化は監査証跡のみに影響することを
  確認済みか

## 副作用範囲

- 追跡後も hook 実行内容は変わらない（git 管理の有無のみの差）
- 別環境で clone しても kosmos パスはその環境では無効であり得るが、
  本 repo は単一マシン運用を前提とする

## 退化経路と rollback

- 追跡後に問題があれば `git rm .devin/hooks.v1.json` で即時復帰可能
- hook 動作自体はローカルの実ファイルに依存し、追跡の有無と無関係

## 指摘一覧

- 🔴 本ファイルは edit 時 enforcement を担う hook 設定そのものであり、
  追跡内容が現行生成物と一致し改竄されていないことをコミット前に
  確認する責務がある
- 🟡 ローカル絶対パスを含む生成ファイルのため、別環境での再現性は
  ない（単一マシン運用のため許容範囲）

## 検証計画

- `python I:/Programming/devin-baseline/tools/implementation_gate/verify.py --root I:/Programming/hapemos-ime --staged` → PASS
- `python I:/Programming/devin-baseline/tools/implementation_gate/verify.py --root I:/Programming/hapemos-ime --unpushed` → PASS
