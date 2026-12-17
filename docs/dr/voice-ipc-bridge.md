# 詳細DR: voice-ipc-bridge

> transport の wire 記述は gate `voice-ipc-pipe-framing`
> （DR: docs/dr/voice-ipc-pipe-framing.md）により訂正済み:
> AF_PIPE はメッセージ境界依存であり u32 長プレフィックスは付かない。
> payload フォーマット（ver/type/gen/seq/tail）は変更なし。

日付: 2026-12-13
状態: under_review（実装未承認）
対象: `TipVoiceInputController/Bridge`（実装済み prototype）へ外部 voice service からの
イベントを届ける local IPC 経路と、Hapemos 側 voice service の新設

> 本 DR は `2026-12-10-mozkey-voice-ime-integration.md` §13 実装分解の
> 項目4「voice service 実装」に相当する。2リポジトリ跨り:
> hapemos-ime 側 gate `voice-ipc-tip-connector` と
> Hapemos 側 gate `voice-ipc-service` が本 DR を共有する。

## 対象範囲

### in_scope

- **wire protocol v1**: TIP ⇄ voice service 間の named pipe バイナリフレーム定義
- **hapemos-ime 側**: named pipe client（受信スレッド + UIスレッド marshal）、
  `TipTextService::HandleVoiceInputEvent` への配線、focus 報告、再接続/timeout、
  malformed frame の fail-closed 処理、単体テスト
- **Hapemos 側**: voice service プロセス（named pipe server、generation/sequence
  発行、focus 接続へのみイベント配送、既存 recorder/ASR/pipeline の再利用）、
  `hapemos voice-service` CLI、単体テスト
- 両側を繋ぐ loopback 統合テスト（test double TIP client で end-to-end 確認）

### out_of_scope

- 実アプリ（Notepad/ブラウザ等）での実機検証 — 別途ユーザー実機作業
- auto-submit / continuous dictation / candidate 選択
- capability token・相互認証（残余リスクとして記録のみ）
- installer/MSI/署名、language bar メニュー、hotkey による voice mode 開始
- microphone capture の新規実装（既存 `recorder.py`/`asr.py` を再利用）
- `commands.proto`、server/session/converter 本体の変更
- punctuation/filler/numeral normalization の音声向け再配置（別 gate）
- password/private/incognito context への注入（bridge 側 fail-closed 済み、維持のみ）

## 参照文書

- `I:/Programming/Hapemos/docs/dr/2026-12-10-mozkey-voice-ime-integration.md`（§5.2 IPC方針、§7.1 セキュリティ条件）
- `docs/dr/mozkey-tip-voice-bridge-prototype.md`（実装済み controller/bridge/probe）
- `I:/Programming/Hapemos/docs/dr/mozkey-update-composition-poc.md`
- `docs/security/invariants.md`、`docs/security/threat_model.md`
- `src/win32/tip/tip_voice_input_controller.h` / `tip_voice_input_bridge.h`
- `I:/Programming/Hapemos/src/hapemos/main.py` / `pipeline.py` / `recorder.py` / `asr.py`

## 設計判断

### 採用

1. **Named pipe、voice service が listen・TIP が outbound connect**
   （統合DR §5.2 準拠）。endpoint: `\\.\pipe\HapemosVoiceInput`。
   TIP 側に listening socket を持たせない。pipe server の ACL は
   「作成 user のみ + NETWORK SID 明示拒否」で loopback のみ許可。

2. **バイナリペイロード + AF_PIPE メッセージ境界**（JSON依存を C++ 側へ入れない）:
   `[u8 version=1][u8 type][u64 generation][u64 sequence][u16 text_len][utf-8 text]`
   - transport: `multiprocessing.connection` の AF_PIPE はメッセージモードで、
     1 WriteFile = 1 メッセージ。**ワイヤ上に長さプレフィックスは存在しない**
     （初版で「u32 len 前置」と誤記述 → gate `voice-ipc-pipe-framing` で訂正）
   - type: TIP→svc `HELLO(1)` `FOCUS(2, +u8 focused)`、
     svc→TIP `BEGIN(3)` `PARTIAL(4)` `FINAL(5)` `CANCEL(6)` `ERROR(7)`
   - `generation`/`sequence`/`text` は `TipVoiceInputEvent` と 1:1 対応。
     controller の state machine がそのまま検証を担う
   - len 上限 64KiB、text 上限は controller の `kMaxTextBytes`(4096) に合わせる

3. **focus 配送**: TIP は接続時と focus 変化時に `FOCUS` を送る。
   service は直近で focused を報告した接続へだけイベントを送る。
   focused 接続が無ければ破棄（どのアプリにも注入しない）。
   複数 focused（race）は最終報告を優先。

4. **Hapemos service は stdlib `multiprocessing.connection.Listener`**
   （`AF_PIPE`）を使う。pywin32 等の新規依存を入れない。
   C++ 側は通常の `CreateFile`/`ReadFile` で接続可能な通常 named pipe。

5. **イベント発生源は既存 pipeline の出力段を差し替える構成**:
   v1 は 1発話単位。録音開始=`BEGIN`、確定テキスト=`FINAL`(+text)。
   partial は v1 では送らない（現行 pipeline が final-only のため）。
   `CANCEL`/`ERROR` は録音キャンセル/ASR失敗に対応。

6. **TIP connector は専用スレッド + message-only window への marshal**。
   既存 probe と同じく、UIスレッド上で `HandleVoiceInputEvent` を呼ぶ。
   pipe 切断/timeout/接続失敗は voice mode cancel として fail-closed。

### 却下

- **protobuf/commands.proto の拡張**: server/session 契約の変更になり、
  まず TIP↔service の実測を優先する（統合DR Option C 方針）
- **TIP 側 listen endpoint**: 全アプリ process に endpoint が生まれ
  攻撃面が増える。service listen + TIP connect の方が局所化できる
- **JSON wire format**: C++ 側に JSON パーサ依存を新規導入する理由がない
- **partial event の v1 実装**: pipeline が final-only で、
  無理に中間結果を出すと generation 管理だけ複雑になる
- **peer image 名による認証**: TIP は arbitrary host process のため
  強い認証にならない（残余リスクとして明記）

## 既存ルールとの整合

- hapemos-ime `docs/security/invariants.md`: network 非到達・bounded size・
  transcript をログへ出さない・data as authority 扱いしない、に従う
- private/password/incognito context の拒否は bridge の fail-closed を維持
- Hapemos 側: local-first、audio/transcript 平文ログ禁止（既存 ObservationLog
  の扱いに倣う）
- 変更が両リポジトリに跨るため、gate は各 repo に `voice-ipc-tip-connector` /
  `voice-ipc-service` として個別に立て、commit trailer は各自の gate id を使う

## DR確認項目

1. named pipe endpoint 名 `\\.\pipe\HapemosVoiceInput` でよいか
2. wire format（バイナリ長さ前置・上記 type 割当）でよいか
3. focus 配送ポリシー（直近 focused 接続のみ・無ければ破棄）でよいか
4. v1 は final-only イベント（partial 非送信）でよいか
5. service は `multiprocessing.connection.Listener`（新規依存なし）でよいか
6. 同一 user 内の悪意 process による接続/注入は残余リスクとして
   許容するか（capability token は後続 gate の検討事項）

## 副作用範囲

- 全 TSF アプリ内の TIP DLL に pipe client スレッドが増える
  （接続試行の CPU/handle コスト、再接続 backoff 必須）
- voice service 異常時に TIP がハングしないことを bounded wait で保証する必要
- `Hapemos` に常駐プロセスが1つ増える（voice-service）
- wire format は両 repo の契約になるため、v1 以後の拡張は version byte で行う

## 退化経路と rollback

- service 未起動/pipe 不在: TIP は接続失敗 → voice mode 非活性。
  通常 typing への影響ゼロ（接続試行はアイドル backoff）
- frame 不正/サイズ超過: 接続を close し voice generation を invalidate
- service crash: TIP 側 disconnect 検知 → 進行中 voice composition を cancel
- rollback: TIP connector は build flag/config で無効化可能にし、
  service は独立プロセスのため停止のみで退化完了

## 指摘一覧

- 🔴 本 gate は prototype の内部入口を外部プロセスから到達可能な IPC へ
  開放する。wire format の検証が甘いとアプリへの任意テキスト注入経路に
  なりうるため、bounded size・未知type拒否・malformed即切断の
  fail-closed は必須である。
- 🟡 TIP は arbitrary host process のため、service 側で client を強く認証できない。
  同一 user/session 内の悪意 process によるイベント注入は残余リスク
  （capability token は別 gate で検討）
- 🟡 focus 報告は TIP 自身の申告ベース。誤報告した TIP へイベントが届く余地がある
- 🟡 multiprocessing Listener の pipe 名は起動ごとランダム生成のため、
  固定名 `HapemosVoiceInput` を使うには `Listener(address=r'\\.\pipe\HapemosVoiceInput')`
  の明示指定が必要。実装時に検証する
- 🟡 partial を後で追加する場合、ASR の中間結果と generation/sequence の
  対応付けを別途設計する必要がある
- 🟢 controller/bridge/probe の fail-closed 基盤は実装済みで再利用可能

## 検証計画

### hapemos-ime（TIP connector）

- frame パーサ単体テスト: 正常系5type、len 超過、途中切断、未知 type、
  text 超過、UTF-8 不正 → すべて fail-closed
- pipe client 単体テスト: server 不在時の backoff、再接続、read timeout
- marshal 経路: 受信スレッド → message-only window → UIスレッドで
  `HandleVoiceInputEvent` が呼ばれること（既存 probe 手法を流用）
- `bazel test`（--config oss_windows -c dbg）+ `bazel build` probe

### Hapemos（voice service）

- frame エンコード/デコード単体テスト（C++ 側と同一仕様）
- focus 配送テスト: 複数接続で直近 focused のみ受信、全blur時は破棄
- 1発話シナリオ: recorder/ASR を stub 化し BEGIN→FINAL(+text) が
  focused client へ届くこと
- malformed client 切断で service が落ちないこと
- `pytest tests -q`、compileall

### 統合（loopback）

- Python test double TIP client（同 frame 実装）で service↔protocol の
  end-to-end を確認。実 TIP は C++ 側 probe で別途確認
- pipe が network から到達不能であること（`\\.\pipe\` のみ・
  ACL に NETWORK 拒否）
