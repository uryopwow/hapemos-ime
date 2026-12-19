# 詳細DR: key-timing-instrumentation

日付: 2026-12-19
状態: closed（2026-12-19 ユーザー判断により計装打ち切り・コードは revert 済み）
gate: `key-timing-instrumentation`
対象: IME フリーズ調査のための OnKey 同期ブロッキングポイント計装（一時コード）

## 対象範囲

### in_scope

- `src/win32/tip/tip_edit_session.h`:
  `TipKeyTimingScope`（RAII・絶対tick + 経過msを
  `%TEMP%\tip_key_timing.log` へ追記）クラス定義の追加
- `src/win32/tip/tip_keyevent_handler.cc`:
  OnKey / OnTestKey 内の同期ブロッキングポイントへの計測適用
- `src/win32/tip/tip_edit_session.cc`:
  commit/focus 経路の計測適用（`output_impl`・`output_doedit`・
  `session_cmd_doedit`・`switch_mode_doedit`・`setfocus_doedit`）
- `src/win32/tip/tip_edit_session_impl.cc`:
  `UpdateContext`（composition/commit の実書き込み）への計測適用
  （`update_context`）
- 本DR・`.devin/implementation_gates/key-timing-instrumentation.json`

### out_of_scope

- 計装対象ロジック自体の変更（計測のみ・挙動不変）
- `tip_surrounding_text.cc` / `tip_text_service.cc` / `client/*.cc` /
  `ipc/*.cc` の変更
- voice 系・focus indicator・zenz 判定ロジックの変更
- 配布物・installer・設定の変更

## 参照文書

- IME フリーズ報告（2026-12-19 ユーザー報告:
  タイピング時にプロセスごと無反応、フィールドフォーカス直後が顕著、
  「viaからIME化の実装始めたあとから」継続、サービス停止時も発生）
- コード解析結果（handoff 2026-12-19 記載）:
  OnKey 1キーあたり IPC 最大2往復 + TF_ES_SYNC edit session 最大3往復が
  アプリ UI スレッド上で逐次実行される構造を確認
- `docs/security/invariants.md`（transcript/個人情報をログへ出さない
  不変条件 — 本計装はキーコードと経過時間のみ記録し、文字内容・
  変換結果・前後文は一切記録しない）

## 設計判断

### 採用案: 呼び出し側での RAII 計測（TipKeyTimingScope）

- OnKey の else 分岐内5ポイントを個別に計測:
  1. `TipSurroundingText::Get`（汎用周辺文 read・TF_ES_SYNC）
  2. zenz fallback `ImeProcessKey`（TestSendKey IPC）
  3. `FillMozcContextForOnKey`（内部の `GetForZenzContext` 拡張 read を含む）
  4. `ImeToAsciiEx`（SendKey IPC）
  5. `OnOutputReceivedSync`（変換結果 write・TF_ES_SYNC）
- OnTestKey の `ImeProcessKey` も `testkey_ipc` として計測
- 記録内容: 絶対tick（`t=`）・計測点名・detail（VK/mode等）・flag・
  経過ミリ秒のみ（文字列・composition・context 本文は記録しない）
- 全キーで記録（スパース化しない）。フリーズ再現時に
  「どの計測点で長時間ブロックされたか」が一意に分かる

### スコープ拡張（2026-12-19・ユーザー承認「良いです」）

初回計装の実測で OnKey 内の計測点に数秒級ブロックが検出されず
（最大 1594ms・Enter の sendkey_ipc のみ）、フリーズは計測範囲外
（commit/focus 経路または状態不整合）と判明。以下を追加:

- ログ行に絶対タイムスタンプ `t=` を付与（エントリ間ギャップで
  フリーズ区間を可視化）
- commit/focus 経路の計測点:
  - `output_impl`: `OnOutputReceivedImpl` 全体（RequestEditSession 待ち含む）
  - `output_doedit`: `SyncEditSessionImpl::DoEditSession`（出力適用）
  - `session_cmd_doedit`: `AsyncSessionCommandEditSessionImpl::DoEditSession`
    （内部で SendCommand IPC を呼ぶ）
  - `switch_mode_doedit`: `AsyncSwitchInputModeEditSessionImpl::DoEditSession`
  - `setfocus_doedit`: `AsyncSetFocusEditSessionImpl::DoEditSession`
    （フィールドフォーカス時の入力スコープ取得・UI更新）
  - `update_context`: `TipEditSessionImpl::UpdateContext`
    （composition/commit の text store 書き込み）
- `TipKeyTimingScope` を `tip_edit_session.h` へ移動（BUILD.bazel 変更を
  回避するため。voice-context-gate が BUILD.bazel を担当中で
  expected_files が競合するため）

### 却下案

- mozc_server / IPC 層への計装: ブロックが「TIP↔サーバー」か
  「TIP↔アプリ(TSF)」かを分けるには呼び出し点の識別が必要であり、
  サーバー側改修は被疑範囲を広げるため却下（まず TIP 側5点で十分）
- サンプリング/閾値ログ（例: 50ms超のみ記録）: フリーズ中の
  「最後に完了した計測点」を知るには全イベントの連続ログが必要。
  ファイルサイズは1日程度のデバッグ利用なら問題にならないため却下
- ETW/DebugView 等の既存トレース基盤: 本 fork に該当基盤がなく、
  追加依存・設定変更が大きいため却下
- ハングダンプ解析のみで特定: ダンプ取得にユーザーの再現タイミング
  合わせが必要で再現性が低い。計装は再現のたびに確実に記録できる

## 既存ルールとの整合

- AGENTS.md「セキュリティ境界の変更には脅威分析」: 本変更は診断用
  TEMP コードでありセキュリティ境界・動作 semantics を変更しない。
  ログに記録するのは VK コードと経過時間のみで、IME が扱う文字内容・
  学習データ・context 本文を含まない（invariants の privacy 契約を維持）
- 「TEMP debug は E2E 確認後に除去」の既存慣行
  （voice 系の `VoiceBridgeDebugLog` / `tip_voice_ui.log` と同型）
  に倣い、本計装も診断完了後に除去する前提

## DR確認項目

- [x] 計装が OnKey/OnTestKey の制御フローを変えない（RAII スコープのみ）
- [x] 記録内容が VK・経過時間・down/up のみで個人情報を含まない
- [x] 既存 debug 計装（voice 系）と同じファイル・同じ手法で一貫
- [ ] フリーズ再現時に `tip_key_timing.log` でボトルネックが一意特定
  できること（実機検証は本DR承認後）

## 副作用範囲

- `mozc_tip64.dll` に `TipKeyTimingScope` が追加されるのみ。
  1キーあたり OnKey/OnTestKey で最大7回 + edit session 経路で
  イベント毎に数回の fopen/fclose。
  デバッグ目的の一時コードであり、本番では除去前提
- ログファイル `%TEMP%\tip_key_timing.log` が増大する
  （長時間タイピングで数MB〜数十MB。診断後に削除）
- 計測自体のオーバーヘッドは fopen/fclose 込みでサブms〜数ms。
  フリーズ計測の精度を損なわない範囲

## 退化経路と rollback

- 計装は単一ファイル・局所的であり、`git revert` または
  `TipKeyTimingScope` ブロックの削除で完全復帰可能
- 計装コードに `TEMP debug` コメントを付し、診断完了後に
  voice 系計装と合わせて一括除去する

## 指摘一覧

- 🔴 なし（計測のみ・挙動不変・privacy invariant 維持）
- 🟡 ログファイルの肥大化（診断期間限定・手動削除で対処）
- 🟡 全キー記録のため高速タイピングで I/O が増える
  （fopen/fclose はローカル temp で実害なし。必要なら閾値フィルタを
  後から追加可能）

## 検証計画

- `bazel build //win32/tip:mozc_tip64` でコンパイル確認
- 実機: 計装 dll をインストール後、通常タイピングで
  `tip_key_timing.log` に各計測点の行が出ることを確認
- フリーズ再現時にログの最後の計測点と経過時間から
  ブロック箇所（TSF read / IPC / write session）を特定
- 診断完了後: 計装除去 → 再ビルド → ログ削除
