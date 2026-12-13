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
