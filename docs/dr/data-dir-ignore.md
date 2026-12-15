# 詳細DR: data-dir-ignore — hapemos-ime の data/ 未追跡解消

## 対象範囲

### in_scope
- `.gitignore` に `/data/` エントリ追加
- 本DR・gate台帳の新規作成

### out_of_scope
- `data/` 配下のファイル内容の変更・削除
- その他のignore規則・ソース変更

## 目的

`data/` は実行時生成物ディレクトリであり、未追跡のまま残置されている。
git status をクリーンに保つためignore化する。

## 参照文書

- devin-baseline AGENTS.md（大容量・生成物をコミットしない）

## 設計判断

### 採用
- `.gitignore` に `/data/` を追加: 実行時データはリポジトリ外管理が筋

### 却下
- data/ をコミット追跡: 実行時生成物を履歴に入れるべきでない
- data/ を削除: 実行中の生成物を消す副作用がある

## 既存ルールとの整合

- git-workflow（生成物をコミットしない）に整合
- AGENTS.md security（実行時データの外部送信・混入防止）に整合

## DR確認項目

- [x] 責務境界: .gitignore のみの変更
- [x] 退化経路: ignore解除は行削除で戻せる
- [x] 副作用: data/ 配下の既存ファイルは無視されるのみ、削除されない

## 副作用範囲

- `.gitignore` 1行追加のみ。`data/` 内ファイルは影響なし

## 退化経路と rollback

- `git revert` または行削除で即時復帰可能

## 検証計画

- [x] `git status --short` で `?? data/` が消えることを確認予定
- `python I:/Programming/devin-baseline/tools/implementation_gate/verify.py --root . --staged`

## 指摘一覧

- 🔴 なし / 🟡 なし
