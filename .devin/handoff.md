## 2026-12-26 【凍結】このファイルは正本ではなくなりました（DR-2026-12-21-handoff-db-migration H5 cutover）

- **handoff の正本は kosmos DB（handoff_entry テーブル）に移行しました。このファイルにはもう書かないでください**
- 書く: MCP `kosmos_handoff_post`（daemon 停止時は自動的に outbox queue → 復旧時 replay でゼロロス）
- 読む: session start 時に当該 repo の直近 handoff が自動注入されます。過去分は全て import 済み
- 人間の閲覧: Mission Control「ハンドオフ」タブ
- このファイルは git 追跡を外れました（履歴参照用に残置・編集しても共有されません）

# hapemos handoff

## 2026-12-12 — hapemos-tip-voice-bridge-prototype（完了）

### 目的

承認済み gate `hapemos-tip-voice-bridge-prototype` に基づき、外部 IPC/ASR/microphone/network/installer を追加せず、内部 synthetic voice event を既存 TSF composition/conversion rendering 経路へ通す review-mode prototype を実装する。

### 完了済み

- `TipVoiceInputController`: generation/sequence state machine、text validation、cancel/error、physical-input invalidation。
- `TipVoiceInputBridge`: privacy/config/InputScope check、synchronous edit session、UPDATE_COMPOSITION、final時 synthetic SPACE、cancel時 REVERT。
- `TipPrivateContext` / `TipTextService` / physical key pathへの配線。`HandleVoiceInputEvent` は非COMの内部入口。
- InputScope policy は空/不明なscopeも拒否する fail-closed 実装（unit test固定済み）。
- probeは process-local COM class object登録 + `TF_IPPMF_FORPROCESS` による process-scoped正式activationを使う。
  manual direct activation（owner不一致でfinal fail-closed）と `ITfClientId` 単独（`TF_E_NOLOCK`）は却下。
  registry/session/installed binary/system-wide registrationは変更しない。
- DR検証結果・gate verification結果を最終PASSへ更新済み。gate status は `verified`。

### 検証済み（全PASS）

- `bazel test` 5 targets（controller/bridge/input_mode_manager/surrounding_text/zenz_context_request）: 5 tests pass
- `bazel build //win32/tip:tip_voice_input_probe`: pass
- probe runtime exit 0 `TIP_VOICE_INPUT_PROBE=PASS`:
  begin/partial/final accepted、composition start/update observed、conversion candidates observed、
  composition_ended=false（non-submit）、stale partial rejected、mozc_owner_clsid_observed=true
- `git diff --check` / registry audit PASS

### 残件

- ~~commit+push~~ commit済み（`015fff1`、`--staged`/`--unpushed` verify PASS、trailer `Gate: hapemos-tip-voice-bridge-prototype` 付き）。
- ~~push blocked~~ **解決済み(2026-12-13)**: `fork` remote
  （`https://github.com/uryopwow/hapemos-ime.git`）を追加し push 済み。
  `fork/main` == ローカル HEAD（`bc123b7`）。`origin`
  （koyasi777/mozkey・upstream）への `ahead 2` は fork 運用では正常。
- 実アプリ（Notepad/browser/Electron）での互換性は未検証。synthetic hostの結果を実機検証済みと誤称しない。
- 後続gate候補: 外部IPC endpoint認証/ACL、実ASR service接続、continuous dictation/auto-submitのlearning semantics審査。

### git状態

- branch: `main`、fork push 済み（`bc123b7` = fork/main）。
  origin(upstream)基準の ahead 2 は `0058a7b` + `bc123b7` で意図どおり。
- working tree は clean（untracked `data/` のみ。生成 validation evidence で commitしない）。

## 2026-12-13 — rename-to-hapemos 実装(gate検証PASS・push blocked)

- Mozkey→Hapemos 全面リネーム実施(~250ファイル): TIP GUID新規発行
  (TS `0af41a61-1d6b-4c42-afe3-d8b35b592050` / Profile `338e8cd5-...`)、
  kProductNameInEnglish="Hapemos"、表示名・wxs・rc・テキスト全置換、
  URL→koyasi777/hapemos-ime、アセット名 Hapemos_v*、
  `*mozkey*`ファイル名→hapemos(BUILD.bazel/workflow/README参照更新済)
- 維持(DR方針): mozc:: namespace、mozc_*ファイル名、MOZKEY_*識別子/環境変数、
  `GetMozkeyMsiVersion`等のAPI名、履歴文書(rename-to-mozkey/mozkey-tip-*)、
  UpgradeCode... → DR記載は新規発行 ec2807b6-... に変更済
- gate `rename-to-hapemos` --staged PASS。pytest: postflight/artifact/contract等
  ローカル実行分は全pass(merge_ut_patchはenv未設定でskip相当)
- ~~push blocked~~ **解決済み(2026-12-13)**: fork remote へ `bc123b7` まで push 済み
- 残件: bazel build実機確認、言語バー表示の実機確認（いずれもユーザー実機操作）
- ~~GitHub repo rename~~ 済み（fork `uryopwow/hapemos-ime`）
- ~~via側 `tools/mozkey_*`/`data/mozkey/` 参照更新~~ 済み（Hapemos `26def1f`）

## 2026-12-13 — ローカルrename mozkey→hapemos-ime 後処理

- deep_sync slug `mozkey-455390c8` → `hapemos-ime-b27b10e1` へ移行
  （active_handoff.json のパス/slug参照書換 + history メトリクスを新dirへマージ。
  旧dirはアーカイブとして残存）
- remote 構成: `origin`=koyasi777/mozkey(upstream)、`fork`=uryopwow/hapemos-ime。
  以後のpush先は `fork`

## 2026-12-13 — voice-ipc-tip-connector 実装(gate検証PASS)

- 共有DR `docs/dr/voice-ipc-bridge.md` に基づく TIP 側コネクタ実装。
  Hapemos voice service (named pipe `\.\pipe\HapemosVoiceInput`) への
  outbound connect + wire v1 バイナリフレーム送受信。
- 新規: `tip_voice_input_frame.{h,cc}` (encode/decode, fail-closed:
  unknown type/bad version/oversize/bad UTF-8 → reject+poison)、
  `tip_voice_input_client.{h,cc}` (overlapped pipe I/O worker thread,
  HELLO送信, FOCUS latest-wins, 3s reconnect backoff, bounded event
  queue 64 → PostMessage marshal)、各 gtest。
- 配線 `tip_text_service.cc`: `kVoiceInputMessage=WM_USER+1` で
  OnVoiceInputMessage → focused ITfContext解決 → HandleVoiceInputEvent。
  focus 報告: OnSetThreadFocus→true / OnKillThreadFocus→false。
  disconnect 検知 → InvalidateAllVoiceInput。
  opt-in: 環境変数 `HAPEMOS_VOICE_INPUT` 未設定では client 非起動
  (rollback: env除去+host再起動)。
- 既存破壊修正: `InvalidateAllVoiceInput` の閉じbrace 2個が commit
  `bc123b7` (rename) で欠落 → tip_text_service_impl がコンパイル不可
  だったのを復旧(本gateの配線作業で発覚)。
- 検証: bazel test 4/4 pass (frame/client/controller/bridge)、
  tip_text_service_impl + tip_voice_input_probe build OK、
  `git diff --check` clean、gate `--staged` PASS。
- stale gate整理: `mozkey-tip-voice-bridge-prototype`(verified)・
  `rename-to-hapemos`(approved/実装push済) → closed(曖昧判定解消)。
- 未コミット残置: `.devin/hooks.v1.json`(kosmos ローカルhook設定)、
  `data/`(生成evidence)。

## 2026-12-14 — E2E 実機検証手順（voice-ipc-bridge）

service 側 loopback スモークは既定 pipe 名で PASS 済み（HELLO/FOCUS/
BEGIN/FINAL 配送 + unfocused drop）。TIP 統合の実機手順:

1. hapemos-ime TIP を OS に登録（既存インストーラ/レジストリ手順。管理者権限）
2. システム環境変数 `HAPEMOS_VOICE_INPUT=1` を設定（対象 host プロセスの
   起動前に有効である必要あり — TIP は Activate 時に env を読む）
3. Hapemos: config.toml で `output.mode = "ime"` にして起動
   （voice service が `\.\pipe\HapemosVoiceInput` を listen）
4. Notepad 等で TSF 入力 → 発話 → FINAL がテキスト注入されることを確認。
   フォーカスを外した状態で発話 → 注入されない（drop）ことを確認
5. service 停止 → 再接続 backoff で typing 影響なしを確認

rollback: env 変数を削除して host 再起動。

### 残件

- `track-kosmos-hooks-config` gate (under_review): `.devin/hooks.v1.json`
  を追跡対象にするかの承認待ち。承認されれば commit 可能。
- 上記 E2E 実機手順はユーザー実機作業
- `data/` は生成 evidence のため意図的に untracked 維持

## 2026-12-14 — voice-ipc-zero-config 実装（gate `voice-ipc-default-on`）

- TIP connector を opt-in → opt-out に変更: `HAPEMOS_VOICE_INPUT=0`
  のみ無効化。未設定/その他の値では既定有効（全 host に pipe client
  常駐。service 不在時は 3s backoff 待機のみ）
- `tools/setup_voice_ime.bat` 追加: 管理者権限で mozc_tip64/32.dll を
  regsvr32 登録/解除するワンコマンド化
- Hapemos 側は `hapemos run --ime` + `run-voice-ime.bat`（gate
  `voice-ime-launch`、別repo）
- 検証: tip_text_service_impl build OK、voice 系 4/4 test pass、
  `git diff --check` clean
- 誰でも導入: (1) setup_voice_ime.bat を管理者実行 (2) run-voice-ime.bat
  を起動 の2手順。rollback: `HAPEMOS_VOICE_INPUT=0` + host再起動、
  または setup_voice_ime.bat /unreg

### voice-ipc-distribution DR（2026-12-14）

- `docs/dr/voice-ipc-distribution.md` 追加（配布構成: 上流 Mozc64.msi +
  Hapemos PyInstaller exe 別配布、選択肢C。モデル非同梱・署名なしは
  残余リスクとして記録）
- Hapemos 側 gate `pyinstaller-packaging` が本 DR を参照
- 残: `//win32/installer:installer` 実機ビルド（`third_party/qt` は
  build_qt.py --release で生成中）

### Mozc64.msi 実機ビルド成功（2026-12-14）

- 前提解消: `build_qt.py --release` で `third_party/qt` 生成済み、
  `tools/dictionary/prepare_daily_dictionary.ps1` で daily 辞書
  生成済み（※ merge-ut 上流スクリプトは Python 3.12+ 構文を要求。
  実行時は Python312 を PATH 先頭にする必要あり — 3.11 だと
  `f'{'\t'.join(entry)}'` で SyntaxError になる）
- `bazel build //win32/installer:installer --config oss_windows` で
  `bazel-bin/win32/installer/Mozc64.msi`（126MB）生成確認
- 残: MSI の実機インストール検証（管理者権限・再起動要）、
  Hapemos exe との end-to-end

### voice-ipc-pipe-framing 修正（2026-12-17）

- E2Eで判明した実バグ: C++ `WrapFrame` が u32 長プレフィックスを付与するが
  `multiprocessing` AF_PIPE はメッセージ境界のみ（長さ無し）→ service が
  version=0 と判定し全 TIP client を fail-closed 切断。実機プローブで実測
- 修正: send は payload 直接 WriteFile、recv は 1 ReadFile=1メッセージで
  `DecodeVoiceInputPayload` 直接。`TipVoiceInputFrameReader`/`kVoiceInputFramePrefixSize` 廃止
- gate `voice-ipc-pipe-framing` 作成(approved→実装)、DR `docs/dr/voice-ipc-pipe-framing.md`、
  bridge.md の transport 記述訂正
- 検証: bazel 4/4 test PASS、`//win32/tip:mozc_tip64` build OK、gate --staged PASS
- コミット `82fe983`（Kosmos task_6a47002a014c）
- **未push**: push hook の --unpushed が upstream=origin/main(書込不可)基準で
  過去16コミットを再検証し、旧 connector コミットの Gate trailer が
  新gateと不一致として FAIL。対処はユーザー判断待ち（--no-verify or
  upstream→fork/main 変更）
- 残: 修正 dll (`bazel-bin/win32/tip/mozc_tip64.dll`) を
  `C:\Program Files (x86)\Mozc\` へ差替（要管理者）+ 対象アプリ再起動 → E2E確認

### E2E 継続デバッグ: bridge がイベントを reject（2026-12-17 続き）

- 修正 dll 配備後も E2E 失敗。計装で断点を特定:
  - `tip_voice_events.log`(EnqueueEvent): BEGIN/FINAL が UI スレッドキューへ到達
  - `tip_voice_ui.log`(OnVoiceInputMessage): `handled accepted=0` →
    **TipVoiceInputBridge::HandleEvent が両イベントを reject**
  - GetFocus/GetTop 成功（drop ログ無し）、mozc_server 正常稼働
- 未コミットの一時計装（検証後に除去予定・意図的に未コミット）:
  - `tip_voice_input_client.cc`: EnqueueEvent → %TEMP%\tip_voice_events.log
  - `tip_text_service.cc`: OnVoiceInputMessage → %TEMP%\tip_voice_ui.log
    （reject_reason も出力するよう拡張済み・dll 再ビルド済み）
  - gate json scope 拡張（計装ファイルをカバー）
- Hapemos 側計装: `voice_service.py` に client connect/focus/emit の
  print（emit type=3 BEGIN / type=5 FINAL、focused 追跡は正常に動作確認済み）
- 次の一手: 配備 dll を再差替（rename .old4 + copy）→ Notepad 再起動 →
  発話 → tip_voice_ui.log の reject=N で原因確定
  （候補: 7=kPrivacyBlocked GetConfig失敗 / 8=kContextBlocked / 9=kScheduleFailed）

### bridge reject 原因絞込み: kScheduleFailed（2026-12-17 続き2）

- reject_reason 計装で確定: BEGIN `reject=9`(kScheduleFailed) =
  `ProbeVoiceStartContext` の RequestEditSession(TF_ES_SYNC|TF_ES_READ) 失敗。
  FINAL `reject=4`(kNoActiveGeneration) は BEGIN 失敗の連鎖
- bridge.cc に probe 内訳ログ追加（req hr / es result / InspectVoiceContext
  の GetDefaultSelection・GetInputScopes 失敗）。gate json expected_files に
  bridge.cc 追加（in_scope だけでは edit block が通らなかった）
- dll 再ビルド済み。次: 差替(.old5)→Notepad再起動→発話→
  tip_voice_ui.log の `probe: req hr=...` で失敗箇所特定

### probe 内訳: GetInputScopes が E_FAIL（2026-12-17 続き3）

- 計装結果: `req hr=S_OK es=E_FAIL` → EditSession は実行され、
  DoEditSession 内 `InspectVoiceContext` の `GetInputScopes` が
  `0x80004005` で失敗 → kScheduleFailed → reject
- `GetReadOnlyAppProperty` 内のどちらか（GetAppProperty or GetValue）を
  特定するため GetAppProperty 直叩きログを追加・dll 再ビルド済み
- 次: 差替(.old6)→発話→`inspect: GetAppProperty hr=...` 確認。
  有力仮説: Notepad が GUID_PROP_INPUTSCOPE 非実装 →
  「スコープ取得失敗=情報なし」扱いへの修正が必要か（password fail-closed
  方針との整合を要検討）

### E2E 根本原因確定: InputScope fail-closed 設計との衝突（2026-12-17 続き4）

- `GetAppProperty`=S_OK/prop有り、`GetValue`=E_FAIL → Notepad は
  GUID_PROP_INPUTSCOPE を未設定（標準的動作。大半のアプリが同じ）
- `IsInputScopeAllowed` は「空/取得不可=プライバシー境界未確認→拒否」の
  意図的 fail-closed（bridge.cc comment・DR の prototype 方針）
- 緩和すると明示宣言された IS_PASSWORD 等は引き続き拒否可能。
  スコープ未宣言のシークレット欄は原理的に検出不能だが物理入力と同じ
  脅威モデルになる
- **方針をユーザーへ提示中（要議論の回答）**: 緩和 / configフラグ付き緩和 /
  fail-closed維持。決定後に実装+計装除去

### fail-closed 設計の経緯確認（2026-12-17 続き5）

- `mozkey-tip-voice-bridge-prototype` DR に明記: 「判定不能は拒否」
  （🔴 privacy boundary 保護）と「InputScope 未取得 host では動かないが
  意図的に採用」（🟡 実アプリ未検証の安全側挙動）
- 今回の Notepad 失敗はこの予告された制約が現実化したもの。
  緩和は「欠陥修正」ではなく「実用化に伴う方針見直し」であり、
  DR 追記（脅威モデル再評価）が必要
- 3選択肢（緩和/configフラグ/維持）を説明済み、ユーザー判断待ち

### 多層 context 判定の設計提案（2026-12-17 続き6）

- ユーザー指示: 「将来性を見据えた設計」→ 単純緩和でなく多層検出へ
- 提案: VoiceContextGate 層構造
  L1 明示 InputScope(sensitive)→拒否(維持)
  L2 UIA IsPassword→拒否(新設・本命)
  L3 ES_PASSWORD(EDIT class)→拒否(新設)
  L4 incognito/in_composition/read-only→拒否(維持)
  L5 全て判定不能→許可（物理入力同等）
- 新規モジュール tip_voice_context_gate.{h,cc}、uiautomationcore 依存追加
- 残リスク: UIA/ES_PASSWORD すり抜けの自作シークレット欄（物理入力同等）
- **ユーザー承認待ち**。承認後: 最小DR→gate→実装→計装除去

### 詳細DR voice-context-gate 作成（2026-12-18）

- `docs/dr/voice-context-gate.md` 作成（状態: under_review、承認待ち）
- 5層判定（InputScope明示/UIA IsPassword/ES_PASSWORD/既存条件/
  全層判定不能→許可）＋脅威モデル再評価＋退路（早期return）
- 承認後: gate json approved 作成 → 実装 → 計装除去 → E2E

### voice-context-gate 実装完了（2026-12-18）

- gate json 作成（approved・approved_by=yoshi）、DR status→approved
- 実装: `tip_voice_context_gate.{h,cc}` 新設（L1 InputScope明示/
  L2 UIA IsPassword/L3 ES_PASSWORD/全層判定不能→許可）、
  InspectVoiceContext を gate 呼出しへ置換、IsInputScopeAllowed を
  空→許可に変更、BUILD.bazel + bazel/win32/BUILD.bazel
  (uiautomationcore) 追加
- pipe-framing gate から bridge.cc/BUILD.bazel を外して曖昧ブロック解消
- 検証: gate_test + bridge_test 2/2 PASS、mozc_tip64 ビルド OK
- **未コミット意図的**: E2E 実機確認を優先（計装dllでgateシグナル観測）。
  実機PASS後に計装除去→クリーンcommit。未コミット=実装+計装混在
- 次: dll差替(.old7)→Notepad→挿入確認→パスワード欄拒否確認

### E2E 第3根因: BEGIN seq=1 で送出（2026-12-18）

- gate 通過後 reject=1(kInvalidEvent) を確認 → サービス側
  `emit` の _next_seq が BEGIN を seq=1 で送出していた
- 修正は Hapemos repo `voice_service.py`（begin は seq=0 固定）
- 残未コミットは実装+計装混在のため実機PASS後に整理してコミット

### IME フリーズ計装 拡張（2026-12-19）

- gate `key-timing-instrumentation` approved（初回 OnKey 5点計装は
  `13d13e0` でコミット・push済み）
- 初回実測: OnKey 内計測点に数秒級ブロックなし（最大 sendkey_ipc
  Enter=1594ms）。フリーズは計測範囲外と判明
- ユーザー追加情報: 「初回文字確定後に文字入力を受け付けない」
- 拡張コミット `65d84f7`（ローカル・未push）:
  - `TipKeyTimingScope` を `tip_edit_session.h` に集約、
    絶対tick `t=` 付与（tip_key_timing_debug.h は gate 競合で断念→削除）
  - 新規計測点: `output_impl`/`output_doedit`/`session_cmd_doedit`/
    `switch_mode_doedit`/`setfocus_doedit`/`update_context`
  - tip_text_service.cc・BUILD.bazel は voice-context-gate との
    expected_files 競合で対象外（focus 実体は edit_session 側で捕捉）
- **push ブロッカー**: `.devin/order_control.json` trailer_mode=enforce
  + repo-local pre-push hook が `origin/main..HEAD`（upstream mozkey
  からの全29コミット）を scan-rev → 過去コミットの trailer 欠落で fail。
  hook 生成元: `I:/Programming/kosmos/tools/install_order_git_hooks.py`
  （push range でなく origin/main 固定）。対処はユーザー判断待ち
  （hook修正 / trailer_mode warn 戻し / push後回し）
- Kosmos-Task: `task_4c7cb11fa5f0`（workspace hapemos-ime。
  旧 task_e20070ae2587 は project workspace=hapemos で mismatch）
- 次: ユーザーが dll 差替（.old9）→アプリ再起動→フリーズ再現→
  `%TEMP%\tip_key_timing.log` 解析

### IME フリーズ計装 打ち切り（2026-12-19）

- ユーザー判断: 数時間の調査で犯人未特定のため計装を中止。
  「ユーザーの実利用報告がほぼイコール」との判断
- `274bdee`: TipKeyTimingScope + 全計測点を revert（コードは
  計装導入前の状態へ完全復帰）
- `fb26eb5`: gate `key-timing-instrumentation` / DR を closed 化
- クリーン dll 再ビルド済み（bazel-bin・計装なし。
  voice-context-gate WIP は作業ツリーに残るため含まれる）
- `%TEMP%\tip_key_timing.log` 削除済み
- **残タスク**: インストール済み dll は計装版のまま → クリーン版への
  差替が必要（Rename-Item .old11 + Copy-Item、アプリ再起動）
- 解析で得た知見（記録）: UIスレッド上の同期ブロッキング候補は
  TF_ES_SYNC edit session grant 待ち（無期限）と mozc_server IPC
  （kDefaultTimeout=30秒）、特に OnCompositionTerminated 内の
  SendCommand(SUBMIT)。フリーズ再発時はこの知見で対処を検討
- push 未完了コミット複数（pre-push の trailer scan が
  origin/main..HEAD 全件対象で過去コミット fail。要方針判断）

## 2026-12-20 — 通達#3（認知アーキテクチャ共通パターン: episode 蒸留型 reflection loop）

- 【全ノード共通】episode → cluster → 蒸留（maker/checker）→ deterministic validation → lifecycle 管理（active/unverified/stale/contested）の反射機構は、AgentOS・Language_Learner・endokosmos で共有すべき認知アーキテクチャの共通パターンとする。reference implementation は kosmos help loop（DR-2026-12-17、`src/kosmos/help*.py`）
- 【全ノード共通】LLM をリアルタイム判断経路に入れない。LLM 生成物は隔離領域にデータとして保存し、決定論的 validation を通過したものだけが利用される設計とする（kosmos help loop・Language_Learner LLM バックグラウンド層・endokosmos reader runtime で独立に収斂した実績あり）
- 【全ノード共通】LLM 出力の構造制約は学習やプロンプト指示に依存せず、decode-time enforcement（grammar/schema constrained decoding）で構成的に保証する。実測証拠は endokosmos `docs/dr/wave6-reader-architecture-pivot.md`
- 【endokosmos】reading episode 基盤として本パターンを採用し、curriculum を実使用から自律成長させる設計を reader runtime v1 後続フェーズに組込む
- 【Language_Learner】LLM バックグラウンド層 spec は本パターンと同型。実装時は kosmos help loop の schema/lifecycle 設計を参照すること
- 【kosmos】help loop は reference implementation と位置づけ、dogfood 計測結果を共有知識化する
