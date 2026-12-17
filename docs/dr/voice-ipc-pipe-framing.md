# 詳細DR: voice-ipc-pipe-framing

日付: 2026-12-17
状態: approved（実機バグ修正）
対象: `TipVoiceInputClient` の AF_PIPE トランスポート実装（WrapFrame/FrameReader）
gate: `voice-ipc-pipe-framing`
上位DR: `docs/dr/voice-ipc-bridge.md`（wire protocol v1 の transport 節を訂正する）

## 対象範囲

### in_scope

- `tip_voice_input_client.cc`: `WrapFrame` 除去、送信は payload をそのまま WriteFile、
  受信は 1 ReadFile = 1 メッセージとして `DecodeVoiceInputPayload` へ直接渡す
  （`ERROR_MORE_DATA` は oversize として fail-closed 切断）
- `tip_voice_input_frame.h/.cc`: `TipVoiceInputFrameReader` と
  `kVoiceInputFramePrefixSize` の廃止（AF_PIPE では不要になった stream deframer）
- `tip_voice_input_frame_test.cc` / `tip_voice_input_client_test.cc`:
  reader/フレーム分割前提テストの削除・置換
- `docs/dr/voice-ipc-bridge.md` および Hapemos 側 `voice_protocol.py` の
  transport 記述訂正（「u32 BE 長プレフィックス」→「メッセージ境界依存」）

### out_of_scope

- プロトコル本体（payload: ver/type/gen/seq/tail）の変更なし — 変わるのは transport のみ
- byte-mode への切替、独自長さプレフィックス設計の採用
- capability token・相互認証、auto-submit、candidate 選択
- 他 gate が抱える機能追加

## 参照文書

- `docs/dr/voice-ipc-bridge.md` §「設計判断」transport frame 記述（本DRで訂正）
- CPython `multiprocessing/connection.py` `PipeConnection._send_bytes`:
  `WriteFile(self._handle, buf)` — buf をそのまま書く。長さプレフィックス無し

## 設計判断

- **採用案**: AF_PIPE の message-mode 境界をそのまま使う
  （TIP 側 WriteFile = 1 メッセージ、ReadFile = 1 メッセージ）。
  Python 側 `send_bytes`/`recv_bytes` とワイヤ上で完全一致する
- **却下案**: 独自 [u32 len][payload] ストリームフレーミング維持 —
  Python 側はプレフィックスを付けないため現状のままでは相互運用不能。
  Python 側を変える選択肢は `multiprocessing` 標準実装との乖離を生み却下
- **根拠（実測）**: 本機プローブで TIP client の HELLO が
  `\x00\x00\x00\x14`+20B の 24B メッセージとして到着し
  `decode_payload` が version=0 として None を返すことを確認。
  Python `send_bytes(encode_hello())` は 20B で正常 decode された

## 既存ルールとの整合

- fail-closed 方針維持: デコード不能・ERROR_MORE_DATA・0バイトは接続切断
- payload は権威ではなくデータ（権限判定に使わない）— transport 変更で変わらず
- upstream mozc 非依存の hapemos 拡張領域内の修正

## DR確認項目

- [x] transport の事実を実測で確認した（プローブ raw ダンプ）
- [x] CPython 実装ソースで send/recv のワイヤ形式を確認した
- [x] payload フォーマット自体に変更がないことを確認した

## 副作用範囲

- `TipVoiceInputFrameReader` 削除 — 当該クラスは client.cc のみで使用
- 既にインストール済みの `mozc_tip64.dll` には旧実装が残るため、
  修正版の反映には dll 差替 + 対象アプリ再起動が必要

## 退化経路と rollback

- git revert で旧実装へ戻せるが、旧実装は E2E で動作しない既知不良のため
  rollback 価値は低い。サービス側 voice_protocol.py の docstring のみ
  訂正の場合は単独 revert 可能

## 指摘一覧

- 🔴 なし
- 🟡 旧 dll が残る環境では新旧混在しうる（dll 差替時の運用注意、実害なし）

## 検証計画

- bazel: `//win32/tip:tip_voice_input_frame_test` `//win32/tip:tip_voice_input_client_test`
- `tip_text_service_impl` ビルド
- gate verify `--staged` `--unpushed`
- 実機: 修正 dll 差替 → 対象アプリ再起動 → Notepad で Pause 発話 →
  テキスト挿入の確認（ユーザー実機作業）
