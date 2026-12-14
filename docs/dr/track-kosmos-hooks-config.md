# DR: track-kosmos-hooks-config — hapemos-ime の .devin/hooks.v1.json 追跡化

## 背景

kosmos hook 管理ツールが `.devin/hooks.v1.json` を生成した。
devin-baseline の DEFAULT_PROTECTED_PATTERNS で本ファイルは protected
扱いであり、コミットには approved gate が必須（`--staged` で実際に
FAIL することを確認済み）。

## 判断対象

生成済みのローカル hook 設定を git 追跡対象にするか。

## 選択肢

1. **追跡する** — Hapemos repo と同様に追跡し、hook 構成の変遷を履歴化。
   欠点: `I:/Programming/kosmos/...` のローカル絶対パスを含み、
   他環境では動作しない内容になる（本repoは単一マシン運用で、
   過去にも絶対パス入り hook 設定を追跡した前例あり）
2. **追跡しない** — untracked のまま維持。hook 動作はローカル完結で
   実害なし。欠点: hook 構成の変更が履歴に残らない

## 3観点

- **構造**: 既存の管理単位（`.devin/`）内のファイル1つ。新規レイヤーなし
- **退化経路**: 追跡後に問題があれば `git rm` で即戻せる
- **確認項目**: hook 内の `kosmos_order_hook.py pre-tool` が
  implementation_gate の protected-edit block を担っていること
  （本セッションで tip_text_service.cc への block を実証済み）—

## 確認項目への回答

- gate enforcement は hooks.v1.json の有無に関わらず commit-msg /
  pre-push フックでも機能する。追跡化は監査証跡の話であり、
  enforcement 自体の前提ではない
- 追跡しない場合もローカル hook は生成済みのまま動作する

## 指摘一覧

- 🟡 ローカル絶対パスを含む生成ファイルを repo に入れることは、
  別環境への再現性を持たない点に注意（単一マシン運用のため許容範囲）
