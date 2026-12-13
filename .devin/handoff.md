# Mozkey handoff

## 2026-12-12 — mozkey-tip-voice-bridge-prototype（完了）

### 目的

承認済み gate `mozkey-tip-voice-bridge-prototype` に基づき、外部 IPC/ASR/microphone/network/installer を追加せず、内部 synthetic voice event を既存 TSF composition/conversion rendering 経路へ通す review-mode prototype を実装する。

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

- commit+push（個別stage、`--staged` verify、trailer `Gate: mozkey-tip-voice-bridge-prototype`、pre-push `--unpushed`）。
- 実アプリ（Notepad/browser/Electron）での互換性は未検証。synthetic hostの結果を実機検証済みと誤称しない。
- 後続gate候補: 外部IPC endpoint認証/ACL、実ASR service接続、continuous dictation/auto-submitのlearning semantics審査。

### git状態

- branch: `main...origin/main`、未push commitなし。
- 未コミット変更: `src/win32/tip/` 既存ファイル変更 + voice bridge/controller/probe/test新規 + gate/DR/handoff。
- `data/` は生成 validation evidence を含む untracked directory。誤ってcommitしないこと。
