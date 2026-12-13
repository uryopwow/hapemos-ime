# 詳細DR: mozkey-tip-voice-bridge-prototype

- date: 2026-12-11
- gate_id: mozkey-tip-voice-bridge-prototype
- status: approved（2026-12-11 ユーザー明示承認「承認」）
- author: devin / reviewer: devin / approver: yoshi

本DRは、Mozkey Windows TIP に音声入力ブリッジの最初の prototype を追加するための
設計審査である。目的は、実音声認識や外部IPCを実装する前に、音声イベントを
既存の TSF composition/rendering 経路へ安全に載せる状態機械と review mode を検証することである。

## 対象範囲

### in_scope

- `src/win32/tip/tip_voice_input_controller.h`
- `src/win32/tip/tip_voice_input_controller.cc`
- `src/win32/tip/tip_voice_input_controller_test.cc`
- `src/win32/tip/tip_voice_input_bridge.h`
- `src/win32/tip/tip_voice_input_bridge.cc`
- `src/win32/tip/tip_voice_input_bridge_test.cc`
- `src/win32/tip/tip_voice_input_probe.cc`
- `src/win32/tip/tip_private_context.h`
- `src/win32/tip/tip_private_context.cc`
- `src/win32/tip/tip_keyevent_handler.h`
- `src/win32/tip/tip_keyevent_handler.cc`
- `src/win32/tip/tip_edit_session.h`
- `src/win32/tip/tip_edit_session.cc`
- `src/win32/tip/tip_text_service.h`
- `src/win32/tip/tip_text_service.cc`
- `src/win32/tip/BUILD.bazel`
- 本DRと `.devin/implementation_gates/mozkey-tip-voice-bridge-prototype.json`

実装内容:

- 音声イベントの内部表現（begin/partial/final/cancel/error、generation、sequence、text）
- context ごとの voice generation/state machine
- `UPDATE_COMPOSITION` を使う partial/final composition 更新
- final 後に synthetic `SPACE` を1回だけ直列化して送り、conversion 状態で停止する review mode
- 物理キー入力・focus/context喪失・composition競合・private/password/incognitoでの voice generation 無効化または拒否
- mock音声イベントを内部API経由で注入する console probe と単体テスト

### out_of_scope

- 外部プロセスとの named pipe/socket/HTTP IPC、network通信、IPC endpoint公開
- 実音声認識、マイク取得、ReazonSpeech/sherpa-onnx、VIA voice service本体
- 本番ユーザー向け hotkey、language bar menu、config UI、installer/署名/MSI変更
- 改造したTIPのシステム-wide install/registration
- auto-submit、continuous dictation、candidate選択、`SUBMIT`/`SELECT_CANDIDATE`
- `commands.proto`、Mozkey server/session/converter本体の変更
- punctuation/filler/numeral normalization、VIA辞書TSV生成、corrections export
- 既存の手打ちcompositionを残したまま音声partialで上書きする混合編集

## 参照文書

- `AGENTS.md`
- `docs/security/invariants.md`
- `docs/security/architecture.md`
- `docs/security/threat_model.md`
- `src/win32/tip/tip_edit_session.cc`
- `src/win32/tip/tip_text_service.cc`
- `src/win32/tip/tip_private_context.cc`
- `src/win32/tip/tip_keyevent_handler.h`
- `src/win32/tip/tip_keyevent_handler.cc`
- `src/win32/tip/tip_surrounding_text.cc`
- `src/protocol/commands.proto`
- `I:/Programming/Hapemos/docs/dr/2026-12-10-mozkey-voice-ime-integration.md`
- `I:/Programming/Hapemos/docs/dr/mozkey-update-composition-poc.md`
- `I:/Programming/Hapemos/docs/dr/voice-composition-preprocess.md`

## 設計判断

### 採用

- prototype では外部IPCを作らず、mock voice service は probe 内の scripted event source とする。
  まずTIP内部の状態機械とTSF適用経路を検証し、最大の攻撃面であるIPC endpointを後続gateへ分離するため。
- voice event は `TipTextService` の内部メソッドで受け、COM interface / preserved key / language bar / installer には公開しない。
  本体TIPに production listener を増やさず、probeと単体テストだけがイベントを注入できるようにするため。
- controller は `TipPrivateContext` ごとの状態として保持する。TSF contextを跨いだ generation 混入を防ぐため。
- `UPDATE_COMPOSITION` は既存の session command/edit session/output rendering 経路に載せる。
  直接 `SetText` や独自描画を行わず、通常のcomposition/candidate UIと同じ適用経路を使うため。
  prototypeでは外部listenerを持たず同期edit sessionを要求し、失敗時は注入しない。
  これは partial/final/cancel の順序性を最優先する実装上の安全側限定であり、
  後続の外部IPC gateでは async queue と generation guard を別途審査する。
- final event では composition update と synthetic `SPACE` を独立した無秩序な投稿にせず、
  generation が有効な間だけ直列化された edit session として適用する。stale partial/finalが conversion を起動しないため。
- final 後は conversion/candidate を表示したまま停止し、Enter等の確定はユーザーの物理操作に任せる。
  PoCで top conversion が常に正しくないと実測済みであり、未確認変換の学習汚染を避けるため。
- voice session開始時に既存compositionまたはconversion中なら注入を拒否する。
  `UPDATE_COMPOSITION` が全置換であり、手打ち内容を破壊する危険があるため。
- password/private/数値PIN系 InputScope では注入しない。prototypeでは InputScope を確認できない場合も fail-closed とする。
  音声テキスト注入は通常キー入力より副作用が大きいため。
- voice session開始時とfinal適用時に `ClientInterface::GetConfig` で `incognito_mode` を確認し、
  trueまたは確認失敗なら注入しない。persistent learning/read semantics を侵さないため。
- event textは UTF-8 として検証し、NUL/改行/制御文字を拒否し、サイズ上限と pending event 数上限を設ける。
  音声サービス出力を authority ではなく untrusted data として扱うため。
- 物理キーを検知したら active voice generation を invalidate するが、そのキー自体の通常処理は変えない。
  ユーザーの編集を後続partialで上書きしないため。

### 却下

- このgateで named pipe server/client を実装する案: voice bridge本体より先にendpoint認証・ACL・ peer validation・resource limitが必要になり、prototypeが過大になるため。
- TIP内でマイク取得やASR推論を行う案: TIPは arbitrary host process にロードされるDLLであり、クラッシュ/遅延/権限/リソース影響が全アプリへ波及するため。
- `SetText` による直接挿入: composition/candidate UI、undo、learning、privacy semantics を迂回するため。
- final で自動Enter/auto-submitする案: PoCで `かんじ`→`感じ` など top conversion誤りが確認されており、誤変換を学習へ定着させるため。
- ASR surfaceをTIP側でひらがなreadingへ逆変換する案: 逆変換誤りをTIPへ持ち込み、責務が重複するため。normalizationは後続voice service側で行う。
- 手打ちcompositionへ音声partialを合成する案: generation/cursor/編集意図の衝突をprototype段階で安全に扱えないため。

## 既存ルールとの整合

- SEC-001: upstreamの通常key input/output rendering経路を再利用し、server/protocol/learning semanticsを変えない。
- SEC-003: host-resident TIPにはASR・マイク・network・外部listenerを追加しない。
- SEC-004: このgateでは外部IPC endpointを作らない。後続IPC gateでendpoint authorizationを審査する。
- SEC-005: event text/generation/sequence/サイズ/制御文字をTIP側で検証する。
- SEC-006: pending event数とtext bytesに上限を設け、probe/service停止時に入力threadをブロックしない設計にする。
- SEC-010: password/private InputScopeとincognito modeをfail-closedで拒否し、transcriptをログへ出さない。
- SEC-011: installed runtimeのInternet communication/telemetryを追加しない。
- SEC-013: voice eventとmodel/ASR出力は authority ではなく untrusted textとして扱う。
- SEC-016: context/generation単位でキャンセルし、stale eventが別contextへ作用しないようにする。
- SEC-018: malformed event、stale generation、composition競合、privacy拒否、non-submitを回帰テストで固定する。
- SEC-019: synthetic host/probeで検証できない実アプリ差分は結果へ明記し、実機検証済みと誤称しない。
- SEC-020: voiceイベントが無い通常typing pathの behavior/latency を変えない。

## DR確認項目

- [x] 外部IPC/network/microphone/ASRを追加しない
- [x] COM公開・installer・language bar・hotkeyを追加しない
- [x] `UPDATE_COMPOSITION` が既存output rendering経路で適用される
- [x] finalでは synthetic `SPACE` までで停止し、`SUBMIT`/`SELECT_CANDIDATE`/Enter合成をしない
- [x] stale generation/sequenceが適用されない
- [x] 物理typing後に音声partialがユーザー編集を上書きしない
- [x] 既存composition/conversion中は注入を拒否する
- [x] password/private InputScopeで注入しない
- [x] incognito modeまたは判定不能時に注入しない
- [x] transcript/text本文をログへ出力しない
- [x] voiceイベント無しの通常typingテストが退化しない

## 副作用範囲

- 本番TIP DLL内に voice controller/bridge コードは入るが、このgateでは外部から到達するlistenerやUI triggerを持たない。
- probe実行時のみ、scripted mock eventが synthetic document host内のcomposition/conversion表示へ適用される。
  profile activationは `TF_IPPMF_FORPROCESS` でprobe process内に限定され、process終了と共に消え、
  registry/sessionのenabled-profile状態や他アプリには影響しない。
- `TipPrivateContext`、`TipKeyeventHandler`、`TipEditSession`、`TipTextService` に限定的な結合が増える。
- 通常typingでは追加の音声I/O、ASR、network、named pipe、timer、worker threadを起動しない。
- 変更ミスがあった場合でも、影響はprobe使用時のcomposition適用に限定される設計とする。通常typing回帰で検証する。
- ビルド対象とテスト時間がわずかに増える。

## 退化経路と rollback

- probeが direct TSF activation/synthetic host で動かない場合でも、改造TIPをシステムへinstallして確認しようとせず、実装を停止して結果と制約を報告する。
- voice event適用に失敗した場合は状態をidleへ戻し、stale eventを捨てる。通常typingは継続できること。
- `UPDATE_COMPOSITION` または synthetic `SPACE` が失敗した場合は後続の音声eventをそのgenerationでは適用しない。
- rollback は単一feature commit群の `git revert`。本gateはinstaller/config/server/protoを変更しないため、環境側のrollbackは不要。
- 後続で外部IPCを追加する場合は、このgateの内部event境界を再利用し、endpoint認証・resource limit・実serviceを別gateで審査する。

## 指摘一覧

- 🔴 `UPDATE_COMPOSITION` は全置換である。stale generationや既存compositionへの適用はユーザーテキスト破壊になりうるため、generation/sequence/context一致と開始時拒否は必須である。
- 🔴 voice eventはアプリへのテキスト注入である。外部processから到達可能なIPCをこのgateで作らず、内部probe入口をCOM公開してはならない。
- 🔴 password/private/incognito判定を弱めると、音声内容や変換学習のprivacy boundaryを侵す。判定不能は拒否とする。
- 🟡 synthetic TSF host/probeは実アプリの完全な代替ではない。Notepad/browser/Electron等の差分は後続の実機検証が必要。
- 🟡 review modeは誤変換学習を減らすが、continuous dictationの効率は低い。auto-submitは別gateでlearning semanticsを確認してから検討する。
- 🟡 InputScopeが取得できない hostではprototypeが動かない可能性がある。これは機能欠損だが、音声注入の安全側挙動として意図的に採用する。
- 🟡 synthetic `SPACE` は server/session 層では実測済みだが、TIP edit session内での直列化には実装差異が残る。probeで検証する。
- 🟡 現行の voice text normalization はTIP側に入れない。mozkey単体probeでは未整形textを使い、VIA統合時はservice側で前処理する。

## 実装メモ（2026-12-11 追記）

- 初期案では既存 async session command 経路を明示していたが、実装審査中に cancel/revert の
  async race と partial/final の追越しリスクが優位と判断し、prototype内では synchronous
  edit session を必須とする fail-closed 実装へ狭めた。通常typing pathは変更しない。
- cancel/error では voice composition が存在した場合のみ `REVERT` を送る。
  cancel前にgenerationを無効化しても、同期edit session内で巻き込みを限定するためである。
- mouse操作によるcandidate確定/取消しは physical key handler を通らないため、次の begin 時に
  TSF上compositionが消えていることを確認できた場合のみ旧generationを完了扱いにする。
- voice eventには外部queueがなく、同時に処理されるpending eventは1件だけである。
  text bytes上限に加え、queue上限は事実上1として扱う。
- probe実装では process-local COM class object (`CoRegisterClassObject`, `CLSCTX_INPROC_SERVER`) を
  probe lifetimeの間だけ登録し、既にシステムへ登録済みのMozc profileを `TF_IPPMF_FORPROCESS` で
  probe process内に限定してactivateする。これによりTSFは正式なtext-service activationとして
  probe buildのTIP codeを起動し、composition owner CLSIDはMozc TIP CLSIDと一致する。
  registry/sessionのenabled-profile状態は変更せず、installer/system-wide registrationも使わない。
  manual `ActivateEx` による direct activation は正式activationではなくowner不一致になるため却下した。
- probe実行にはマシン上にMozc/Mozkey profileの登録自体が存在することが前提だが、
  実際にロード・実行されるのはprobe buildのcodeであり、installed binaryではない
  （probe出力 `probe_class_factory_service_observed=true` で確認）。

## 検証計画

1. `tip_voice_input_controller_test` を先に追加し、module不在で失敗することを確認する。
2. `src/` で次を実行する（本機ではbazeliskをnpx経由で起動し、LLVMを明示する）:
   `BAZEL_LLVM=I:/Programming/hapemos-ime/src/third_party/llvm npx --yes @bazel/bazelisk test --config oss_windows -c dbg --test_output=errors //win32/tip:tip_voice_input_controller_test //win32/tip:tip_voice_input_bridge_test`
3. 既存の関連testを実行する。少なくとも:
   `BAZEL_LLVM=I:/Programming/hapemos-ime/src/third_party/llvm npx --yes @bazel/bazelisk test --config oss_windows -c dbg --test_output=errors //win32/tip:tip_input_mode_manager_test //win32/tip:tip_surrounding_text_test //win32/tip:tip_zenz_context_request_test`
4. `src/` で probeを build する:
   `BAZEL_LLVM=I:/Programming/hapemos-ime/src/third_party/llvm npx --yes @bazel/bazelisk build --config oss_windows -c dbg //win32/tip:tip_voice_input_probe`
5. probeの basic review scenario で、partial composition更新、final後conversion表示、未確定停止、物理typing後のstale partial拒否、private/password拒否を確認する。
6. transcript本文ではなく状態名・件数・世代番号だけを出力することを確認する。
7. `git diff --check` を実行する。
8. `python I:/Programming/devin-baseline/tools/implementation_gate/verify.py --root I:/Programming/hapemos-ime --staged`
9. commit+push前に `Gate: mozkey-tip-voice-bridge-prototype` trailerを付け、pre-push `--unpushed` PASSを記録する。
10. 実施できなかった検証はDR結果とhandoffへ明記し、実機互換性を検証済みと誤称しない。

## 検証結果（2026-12-12 最終）

### 単体テスト / build

- PASS: `//win32/tip:tip_voice_input_controller_test` / `//win32/tip:tip_voice_input_bridge_test`
  （`--config oss_windows -c dbg`、2 tests pass）。
- PASS: `//win32/tip:tip_input_mode_manager_test` / `//win32/tip:tip_surrounding_text_test` /
  `//win32/tip:tip_zenz_context_request_test`（3 tests pass。voiceイベント無しの通常typing経路の退化なし）。
- PASS: `//win32/tip:tip_voice_input_probe` の debug build。
- PASS: `git diff --check`（exit 0）。
- PASS（registry audit）: `python I:/Programming/devin-baseline/tools/implementation_gate/verify.py --root I:/Programming/hapemos-ime`。

### probe runtime（process-scoped profile synthetic host）

probe exit 0、`TIP_VOICE_INPUT_PROBE=PASS`。最終出力の要点:

- `probe_mode=process_scoped_profile_synthetic_host`、`scripted_conversion_backend=true`
- `CoRegisterClassObject_ProbeTip=0x00000000` / `ActivateProfile_ForProcess=0x00000000`
- `probe_class_factory_service_observed=true`（installed binaryではなくprobe buildのTIP codeが起動）
- `begin_accepted=true` / `partial_accepted=true` / `final_accepted=true`（reject_reasonは全てnone）
- `stale_reject_reason=no_active_generation` / `stale_partial_rejected=true`
- `composition_started=true` / `composition_updated=true` / `composition_ended=false`
- `owner_probe_succeeded=true` / `mozc_owner_clsid_observed=true`（composition所有権がMozc TIP CLSIDと一致）
- `conversion_candidates_observed=true`（final後のsynthetic `SPACE`でcandidate表示まで到達）
- `gate_voice_events=PASS` / `gate_stale_partial=PASS` / `gate_composition_observed=PASS` /
  `gate_review_candidates=PASS` / `gate_non_submit=PASS`

これにより partial→final の本来scenarioで、composition更新・review mode conversion表示・
未確定停止・stale partial拒否が end-to-end で観測できた。

### 解決済みの診断経緯

- 当初の manual direct activation では `ActivateEx` が key event sink初期化で `E_INVALIDARG` を返し、
  composition owner CLSIDがMozc TIP CLSIDとして観測されず（正式activationではないため）、
  `TipCompositionUtil::GetCompositionView` がpartial compositionをMozc所有として認識せず
  finalは `schedule_failed` でfail-closedしていた。これはvoice状態機械の欠陥ではなく
  activation経路の所有権境界だった。
- `ITfClientId::GetClientId` によるmanual activation診断も function-provider adviseが
  `TF_E_NOLOCK` で失敗し、正式なTSF text-service activationを再現できないことを確認した。
- 上記を受け、probeは process-local COM class object登録 + `TF_IPPMF_FORPROCESS` による
  process-scoped正式activationへ切り替えた。DRの制約どおり、改造TIPのsystem-wide
  install/registrationやregistry/session状態の変更は行っていない。

### 制約・残存リスク

- probeは `scripted_conversion_backend=true` を明示するtest-only backendを使う。
  converter correctnessの証拠ではなく、TIP/TSF edit-session経路へ deterministic outputを
  載せるためのprobe内実装である。
- synthetic document hostは実アプリの完全な代替ではない。Notepad/browser/Electron等の
  実アプリ差分、特にInputScope取得可否やsurrounding text挙動は未検証であり、
  実機互換性を検証済みとは主張しない。
- InputScopeが取得できないhostではprototypeはfail-closedで動かない（意図的な安全側挙動）。
- transcript本文はprobe出力へ含めていない。出力は状態名、truth value、text length、
  composition件数、generationの成否のみである。
- 未実施: `--staged` / `--unpushed` gate検証。commit時に実施して記録する。
