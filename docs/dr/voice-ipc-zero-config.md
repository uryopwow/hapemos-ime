# 詳細DR: voice-ipc-zero-config — voice 入力のデフォルト有効化とワンコマンド導入

> 共有DR: `voice-ipc-bridge` の運用簡略化。
> hapemos-ime 側 gate `voice-ipc-default-on` と
> Hapemos 側 gate `voice-ime-launch` が本 DR を共有する。

## 対象範囲

### in_scope

- hapemos-ime: TIP connector の有効化判定を opt-in → opt-out に変更
  （`HAPEMOS_VOICE_INPUT=0` のみ無効化。未設定/その他値は有効）
- hapemos-ime: TIP 登録を1コマンド化する setup スクリプト追加
- Hapemos: `hapemos run` に `--ime` フラグ追加（config.toml 編集なしで
  `output.mode="ime"` 相当を起動）
- Hapemos: 起動ワンライナー bat 追加（任意。`scripts/` または
  `run-voice-ime.bat`）

### out_of_scope

- wire protocol / focus 配送ポリシー / frame 仕様の変更
- capability token 等の endpoint 認証（別 gate の検討事項）
- TIP installer 本体の変更（regsvr32 手動登録の簡略化のみ）
- output.mode の既定値変更（`--ime` は明示起動フラグ）

## 参照文書

- `docs/dr/voice-ipc-bridge.md`（wire v1・focus 配送・fail-closed）
- `src/win32/tip/tip_text_service.cc` ActivateEx（現在の opt-in 実装）
- `src/hapemos/main.py`（`output.mode == "ime"` で VoiceService 起動）
- `src/hapemos/cli.py`（`hapemos run` 起動経路）

## 設計判断

### 採用

- **opt-out 既定有効**: 「誰でも使える」が要求。env 未設定の一般
  ユーザーで connector が動くことが既定になる。無効化は
  `HAPEMOS_VOICE_INPUT=0` だけが意味を持つ単純規約にし、
  rollback の簡潔性を維持する（env=0 で host 再起動すれば即退化）
- **setup スクリプト**: 管理者権限で `regsvr32` する bat を
  `tools/setup_voice_ime.bat` に置く。32/64bit DLL の bazel 出力を
  検出して登録する
- **`--ime` フラグ**: Config.load() 後に `output["mode"]="ime"` を
  上書きするだけの薄い引数。config.toml を触らず起動できる
- **起動 bat**: `run-voice-ime.bat` = `.venv` の hapemos を
  `--ime` 付きで起動する薄いラッパー

### 却下

- output.mode の既定値を `"ime"` に変更: 従来の paste 出力ユーザーの
  既定動作を壊すため却下。`--ime` 明示で mode を切り替える
- env 値を複数解釈（"off"/"false"/"no" 等）: 規約を複雑にするだけ
  で誰も使わない。`0` だけで十分
- 常駐化・OS サービス化: 本 gate の範囲外（後続で検討可能）

## 既存ルールとの整合

- `tip_text_service.cc` は protected（編集には approved gate 必須）
- `src/hapemos/cli.py`・`tools/` 配下も protected
- voice-ipc-bridge DR の rollback 要件「build flag/config で無効化
  可能」は env opt-out で継続して満たす
- セキュリティ: connector が既定で動くことで、全 host プロセスに
  pipe client が常駐する。接続先は同一 user 内のローカル pipe のみで、
  TIP は listen しない（受動側の攻撃面増加はなし）。悪意ある同一
  user プロセスからの注入リスクは voice-ipc-bridge DR に記録済みの
  残余リスクであり、本変更で拡大しない

## DR確認項目

1. TIP connector をデフォルト有効にしてよいか（env 未設定でも
   pipe client スレッドが全 host に常駐する）
2. 無効化規約を `HAPEMOS_VOICE_INPUT=0` のみでよいか
3. `hapemos run --ime` の形でよいか（config.toml 既定値は変えない）
4. setup スクリプトは regsvr32 ベースでよいか（mozc 系 TIP の
   標準登録手順。実 installer とは別物）

## 副作用範囲

- 全 TSF host プロセスで pipe client スレッドが常駐化（service 不在
  時は 3 秒 backoff の WaitNamedPipe 失敗ループ。CPU 影響は極小）
- `HAPEMOS_VOICE_INPUT=1` を既に設定している環境では挙動不変
- `HAPEMOS_VOICE_INPUT` に `0` 以外を設定していた環境は、従来「有効」
  扱いだった挙動が「有効」のまま変わらない（後方互換）

## 退化経路と rollback

- 無効化: `HAPEMOS_VOICE_INPUT=0` を設定して host プロセス再起動
- setup スクリプト: `regsvr32 /u` による解除手順を同スクリプトで提供
- `--ime` フラグ: 付けなければ従来通り（paste 出力）

## 指摘一覧

- 🔴 既定有効化により、本機能を意図しない環境でも pipe client が
  常駐する。同一 user/session 内の悪意プロセスからの注入は
  voice-ipc-bridge DR の残余リスクを継承する（capability token は
  別 gate の検討事項であり、本 gate では扱わない）
- 🟡 setup スクリプトは regsvr32 ベースで、言語バーへの登録や
  完全な IME 切替は含まない。完全な導入は従来のインストーラ経路
- 🟡 `hapemos run --ime` は mode 上書きのみ。`config.toml` で
  `output.mode="ime"` と `--ime` なしで起動した場合は従来どおり
  config が優先され一貫する

## 検証計画

### hapemos-ime

- `bazel test --config oss_windows -c dbg` で既存 voice テストが
  壊れないこと
- `tip_text_service_impl` / `tip_voice_input_probe` ビルド成功
- gate verify `--staged` / `--unpushed` PASS

### Hapemos

- `pytest`（既存 227 件 + cli 周辺）全 pass
- `hapemos run --ime` で `cfg.output["mode"]=="ime"` が
  VoiceService 起動に反映されることを確認（単体 or 起動ログ）
- gate verify `--staged` / `--unpushed` PASS
