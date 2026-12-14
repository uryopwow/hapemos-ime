# 詳細DR: voice-ipc-distribution — Mozc MSI + Hapemos exe 配布形態

> 共有DR: `voice-ipc-bridge` / `voice-ipc-zero-config` の配布面。
> Hapemos 側 gate `pyinstaller-packaging` が本 DR を参照する。
> （hapemos-ime 側の MSI ビルドは上流資産の実機検証であり、
> 別途 gate を立てる場合は本 DR を共有する）

## 対象範囲

### in_scope

- Hapemos: PyInstaller `--onedir` による `dist/hapemos/` 生成
  （エントリ `tools/pyinstaller_entry.py`、再現用 `hapemos.spec` +
  `tools/build_exe.bat` をリポジトリ保持）
- Hapemos: `.gitignore` に `build/`（PyInstaller 中間生成物）追加
- hapemos-ime: `//win32/installer:installer` の実機ビルド検証
  （`third_party/qt` 前提生成を含む、配布物は `Mozc64.msi`）

### out_of_scope

- コード署名（SmartScreen 警告は既知。一般配布時に別途検討）
- TIP + exe の単一 installer 統合（将来検討）
- ASR モデルの配布物同梱（初回起動時 HF 自動DLの既存挙動を維持）
- wire protocol / focus 配送 / capability token

## 参照文書

- `docs/dr/voice-ipc-zero-config.md`（既定有効化・ワンコマンド導入）
- `docs/dr/voice-ipc-bridge.md`（wire v1・focus 配送）
- `src/win32/installer/`（上流 MSI 定義）
- `tools/build_qt.py`（third_party/qt 生成）

## 設計判断

### 採用

- **上流 MSI + exe 別配布（選択肢C）**: TIP は mozc 公式同等の
  完全インストーラ経路（`Mozc64.msi`）を実機ビルドして使う。
  言語バー登録・アンインストール・custom action まで上流資産が
  そのまま効く。Hapemos 側は独立した exe 配布とし、TIP MSI への
  同梱は行わない（voice 以外でも使える IME 製品としての分離）
- **PyInstaller onedir**: onefile は起動時展開コストと AV 誤検知
  リスクがあるため onedir を採用。`multiprocessing.freeze_support`
  を entry で呼び、`cli.main` を起動点にする
- **モデル非同梱**: faster-whisper / sherpa-onnx のモデルは初回
  起動時の HF 自動DLに委ね、配布サイズを抑える

### 却下

- **WiX 単一 MSI（選択肢A）**: exe + TIP dll の最小同梱は手軽だが、
  TIP が mozc 公式 install 経路を外れる（言語バー・custom action を
  自前実装必要）ため今回は却下
- **Inno Setup（選択肢B）**: 新規ツール導入が前提。上流 MSI が
  ビルド可能なら不要と判断

## 既存ルールとの整合

- 生成物（`dist/` `build/`）はコミット対象外（`.gitignore`）
- `config.toml` は同梱せず example を同梱（`.gitignore` の現行契約維持）
- 署名なしバイナリの配布は本スコープでは検証対象としない

## DR確認項目

- 🔴 署名なし exe/MSI は SmartScreen 警告が出る。一般公開前に
  コード署名を検討すること（本 DR のスコープ外）
- 🟡 onedir 配布形態（zip or 簡易 installer）は未定。初回は zip を想定
- 🟡 初回起動時モデルDLはネットワーク必須（従来挙動と同一。
  offline 要件が求められる配布ではモデル同梱が必要になる）

## 副作用範囲

- リポジトリ追加物: `tools/pyinstaller_entry.py`, `tools/build_exe.bat`,
  `hapemos.spec`, `.gitignore` 1行
- 実行時挙動の変更なし（パッケージングのみ）
- PyInstaller を dev 依存として `.venv` に導入（配布物に影響なし）

## 退化経路と rollback

- exe 配布に問題がある場合: 従来どおり `.venv` + `run-voice-ime.bat`
  経路がそのまま使える（本 DR は新経路追加のみ、既経路は無変更）
- spec/entry を削除すればソース配布のみの状態に完全復帰

## 指摘一覧

- 初回検証で `cli.py` 直接指定は相対 import で失敗 → ラッパー
  エントリ必須（`tools/pyinstaller_entry.py`）
- `dist/hapemos/` は約280MB（onnxruntime/ctranslate2 等含む）

## 検証計画

### Hapemos

- `tools/build_exe.bat` → `dist/hapemos/hapemos.exe --help` / `health`
  / `run --ime` の起動確認（hotkey listener + dispatch loop 到達）
- `.venv/Scripts/python -m pytest tests -x -q` 全パス

### hapemos-ime

- `build_qt.py --release` で `third_party/qt` 生成後、
  `bazel build //win32/installer:installer --config oss_windows`
  で `Mozc64.msi` 生成を実機確認
