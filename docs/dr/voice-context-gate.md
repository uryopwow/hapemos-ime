# 詳細DR: voice-context-gate

日付: 2026-12-18
状態: under_review（承認待ち）
対象: `TipVoiceInputBridge` の context 判定（InputScope fail-closed の多層化）
gate: `voice-context-gate`
上位DR: `docs/dr/mozkey-tip-voice-bridge-prototype.md`（「判定不能は拒否」方針の再評価）、`docs/dr/voice-ipc-bridge.md`

## 対象範囲

### in_scope

- 新規 `src/win32/tip/tip_voice_context_gate.h` / `.cc`:
  層化された context 許可判定。複数の独立検出経路を評価し、
  「陽性シグナルのみ拒否・信号欠落は許可」を返す
- `tip_voice_input_bridge.cc`: `InspectVoiceContext` /
  `ProbeVoiceStartContext` / `IsInputScopeAllowed` の判定を
  context gate 呼び出しへ置き換え。InputScope 空/取得不可を
  拒否から L5 許可へ変更
- `tip_voice_input_bridge_test.cc`（存在する場合）または
  新規 `tip_voice_context_gate_test.cc`: 層別判定の単体テスト
- `src/win32/tip/BUILD.bazel`: 新規ソースと `uiautomationcore.lib` 依存追加
- 本DR・`docs/dr/voice-ipc-bridge.md` の fail-closed 記述の更新

### out_of_scope

- `TipVoiceInputController` の状態機械・イベント検証（変更なし）
- wire protocol / AF_PIPE トランスポート（別 gate 済み）
- 通常タイピング経路・変換・学習の変更
- TIP 側のユーザー設定 UI / config 機構の新設
- サービス側（Hapemos repo）の変更
- installer / 配布構成の変更

## 参照文書

- `docs/dr/mozkey-tip-voice-bridge-prototype.md`（SEC-010、🔴161行
  「判定不能は拒否」、🟡164行「InputScope 未取得 host では動かない」）
- `docs/security/invariants.md`、`docs/security/threat_model.md`
- `docs/dr/voice-ipc-bridge.md`（bridge fail-closed 維持の記述）
- 実機計測: Notepad で `GetAppProperty(GUID_PROP_INPUTSCOPE)`=S_OK だが
  `GetValue`=E_FAIL（プロパティ未設定）。標準的アプリの挙動

## 設計判断

### 採用案: 多層シグナル判定（VoiceContextGate）

層構造。上位層の陽性は即拒否、全層判定不能なら許可:

- L1 明示 InputScope（`IS_PASSWORD`/`IS_PRIVATE_*`/PIN/数値系等、
  既存 `BlocksTypingSound` 相当）→ 拒否。取得できた場合のみ評価
- L2 UIA `IsPassword`（`IUIAutomation` の focused element）→ true なら拒否。
  ブラウザ `<input type=password>`・WPF/WinUI PasswordBox・
  Edge WebView 等、InputScope 未宣言でも検出できる本命層
- L3 ネイティブ `ES_PASSWORD`（フォーカス HWND が EDIT クラスかつ
  `GWL_STYLE & ES_PASSWORD`）→ 拒否。旧式 Win32 パスワード欄を網羅
- L4 既存ブロック条件（incognito config / in_composition /
  selection・context 取得失敗）→ 拒否（現行維持）
- L5 上記すべて判定不能/未宣言 → 許可（物理入力と同等の脅威モデル）

各層は「API 呼び出し自体の失敗」を陰性（その層のみスキップ）として扱い、
呼出し失敗を以て全体を拒否しない。拒否は陽性シグナルのみ。

### 却下案

- 単純緩和（空/失敗→無条件許可）: UIA/ES_PASSWORD という実効層を
  捨てるため却下。追加コストに対し検出力が大きく劣る
- config フラグ付き緩和: TIP 側に設定経路が存在せず新設が必要。
  既定 false では機能が死に、既定 true では本案と同義。工数対効果で却下
- fail-closed 維持: 大半のアプリで機能が使用不能のまま。E2E が恒久的に
  失敗し実用にならないため却下
- allowlist/denylist: 将来の拡張層として検討余地は残すが、メンテコストと
  網羅不能性から現段階では却下

## 既存ルールとの整合

- SEC-010「password/private InputScope と incognito を fail-closed で拒否」:
  明示宣言に対する拒否は維持（L1/L4）。変更は「InputScope 未取得」を
  拒否から許可へ。ただし L2/L3 で未宣言パスワード欄の検出を補強し、
  実効的な privacy boundary はプロトタイプより強化される
- prototype DR 🟡164行「取得不能では動かないが意図的に採用」:
  当時は実アプリ未検証の安全側選択。実機で「標準的アプリの全滅」を
  確認したため方針を見直す。本DRがその再評価記録
- AGENTS.md「セキュリティ境界の変更には脅威分析が必要」: 本DRの
  脅威モデル節が該当分析

### 脅威モデル再評価

- 変更前の防御: 入力経路レイヤーで唯一 InputScope を信用し、
  欠落を拒否 → 実効的には「ほぼ全アプリ拒否」（機能不可用）
- 変更後の防御: UIA `IsPassword` + `ES_PASSWORD` + 明示 InputScope の
  三経路でシークレット欄を検出。未宣言の一般欄のみ許可
- 残存リスク: UIA/ES_PASSWORD/InputScope すべてをすり抜ける自作
  シークレット欄（GDI 自前描画等）には音声テキストが注入可能。
  ただしその欄は物理キーボード/IME 入力も受け付ける場所であり、
  音声注入特有のリスク増分は「画面を見ずに発話した内容が入る」点のみ。
  レビューモード（下線付き未確定表示・自動確定なし）により
  注入先と内容は画面に可視化される
- transcript をログへ出さない invariant は変更しない

## DR確認項目

- [x] InputScope 取得失敗の原因を実機計測で特定済み
  （GetValue E_FAIL＝プロパティ未設定、Notepad）
- [x] `GetAppProperty` 自体は成功することを確認（プロパティ不在ではない）
- [x] UIA `IUIAutomation` が Windows 既定で利用可能であること（確認済み前提、
  実装時に link 検証）
- [ ] ES_PASSWORD 検出が TSF 無効欄を含め誤判定しないか実機確認
- [ ] ブラウザ（Edge/Chrome）の password input で UIA IsPassword=true を
  実機確認

## 副作用範囲

- `mozc_tip64.dll` が `uiautomationcore.dll` に新規依存（Windows 標準同梱、
  追加配布物なし）。TSF ホストプロセスごとに UIA クライアント初期化が
  走る（軽量、失敗時は当該層スキップ）
- InputScope 未取得アプリで音声注入が動作し始める（挙動変更・本改修の目的）
- 既存の `IsInputScopeAllowed` セマンティクス変更に伴い、
  「空→拒否」を期待する単体テストは更新が必要

## 退化経路と rollback

- gate 内部で「全層判定不能→拒否」に戻す定数/早期returnを残し、
  1 行変更で旧挙動へ即復帰可能な構成にする
- git revert で完全復帰。wire/protocol 無関係のため部分 revert 容易

## 指摘一覧

- 🔴 なし（本変更自体が privacy 判定の再設計であり、判定不能を許可へ
  変える点は脅威モデル節で明示・承認対象とする）
- 🟡 UIA/ES_PASSWORD をすり抜けるカスタム描画シークレット欄は残存
  （物理入力同等リスク。レビューモード可視化が緩和策）
- 🟡 UIA 初期化が TIP ロード先の全プロセスで走る（わずかな起動コストと
  依存増。フォーカス取得時の遅延は無視できる想定だが実機確認要）

## 検証計画

- bazel: 新規 `//win32/tip:tip_voice_context_gate_test` +
  既存 `tip_voice_input_bridge_test` / `tip_voice_input_controller_test`
- `//win32/tip:mozc_tip64` ビルド + gate verify `--staged` `--unpushed`
- 実機: 修正 dll 差替後、Notepad で挿入成功、
  Edge/Chrome の password 欄・Windows サインイン系で拒否されることを確認
- デバッグ計装（tip_voice_events/ui.log）は本改修の E2E 確認後に除去
