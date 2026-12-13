# DR: rename-to-hapemos (mozkey側)

gate_id: `rename-to-hapemos`

## 対象範囲

### 変更するもの

- `src/win32/base/tsf_profile.cc` — `kMozcTextService`/`kMozcProfile` を
  hapemos専用の新規GUIDに置き換え(mozc共存可能な独立IME化)
  - TextService: `0af41a61-1d6b-4c42-afe3-d8b35b592050`
  - Profile: `338e8cd5-b832-4173-80ff-febaf70717e4`
- `src/base/const.h` — `kProductNameInEnglish` `"Mozc"`→`"Hapemos"`、
  `kProductPrefix` `"Mozc"`→`"Hapemos"`、
  `kEventPathPrefix` `"mozkey.event."`→`"hapemos.event."`、
  `MOZKEY_SUPPRESS_LIVE_CONVERSION_PID` → `HAPEMOS_...`
- `src/base/system_util.cc` — Linux profile `~/.mozkey`/`mozkey` → `~/.hapemos`/`hapemos`
- `src/win32/tip/tip_resource.rc` — 非Google枝の表示名 `"Mozkey"`→`"hapemos"`
  (IDS_IME_DISPLAYNAME, IDS_TEXTSERVICE_DISPLAYNAME_SYNONYM, IDS_ABOUT,
  IDS_*WINDOW, FileDescription 等)
- `src/win32/installer/installer_oss_64bit.wxs` — `"Mozkey"`→`"hapemos"`
  (Package Name, Launch Condition, Feature Title 等58箇所)
- `src/win32/installer/installer_64bit.wxs` — 同上(23箇所、非Google枝)
- `src/win32/installer/build_installer.py` — `branding == 'Mozc'` の
  UpgradeCode `DD94B570-B5E2-4100-9D42-61930C611D8A` → 新規GUID
  `ec2807b6-c961-4240-8c49-0bb18d9bc0d6`
- `README.md`/`docs/`/`tools/` 等のユーザー可視ドキュメント表記
- `src/base/version.h` コメント等の製品名表記(API名は維持)

### 変更しないもの

- namespace `mozc::`・ファイル名 `mozc_*`・bazelターゲット名 — upstream merge追従のため
- DLLファイル名 `mozc_tip32/64.dll` — 内部成果物名として維持(upstream追従)
- 内部API名(`GetMozkeyReleaseVersion`等の関数名) — 機械的renameの波及的コストが
  upstream merge衝突リスクを上回るため、今回は表示名のみ変更
- `I:\Programming\mozkey` ローカルディレクトリ名 — GitHub rename時に一緒に対応
- Google_JAPANESE_INPUT_BUILD枝の全文字列(本製品では未使用)
- `SECURITY.md`/`CODE_SIGNING_POLICY.md`/`AGENTS.md` の運用ルール本文

## 参照文書

- `I:/Programming/Hapemos/DESIGN.md` 命名(確定)/命名の由来
- `I:/Programming/Hapemos/docs/dr/rename-to-hapemos.md`
- ユーザー指示: 「Hapemosでいくか?」「内部も統一した方が筋が通る」
  GUID新規発行「OK」、リポジトリ hapemos-ime「推しでいい」

## 設計判断

- **採用: GUID新規発行** — 現状はMozcのGUIDを継承しておりmozcと共存不能。
  新GUIDによりmozc/Google日本語入力と独立したIMEとして登録される。
  一度発行したGUIDは以後一切変更しない
- **採用: kProductNameInEnglish を Hapemos に変更** — インストール先・
  `%LOCALAPPDATA%`・TSF登録表示名の全てがこれに従うため、ここが改名の軸。
  副作用: 既存の `%LOCALAPPDATA%\Mozc` プロファイルは移行されない
  (mozkeyはリリース前プロトタイプであり、実運用ユーザーがいないため
  移行コードは実装しない。辞書等が必要なら手動コピー)
- **採用: 内部識別子(API名・namespace・ファイル名)は維持** — 
  upstream mergeの衝突コストを避ける。ユーザー可視面のみ統一
- **採用: UpgradeCode新規発行** — 旧Mozkey MSIと別製品として扱い、
  旧製品検出時のアンインストール誘導は今後のインストーラ改善で対応

## 既存ルールとの整合

- mozkey AGENTS.md: upstream mozcのセキュリティ機構・オフライン契約は
  一切変更しない(識別子のみ)
- 「変更はスコープ限定・既存入力動作を壊さない」に整合 —
  入力経路・変換意味・学習は不変

## DR確認項目

- [x] GUIDが新規発行でmozc/既存mozkeyと衝突しないか
- [x] 非Google枝のみ変更(GOOGLE_JAPANESE_INPUT_BUILD枝は不変)
- [x] UpgradeCodeが新旧で別GUIDか
- [x] `Mozkey`/`mozkey` のユーザー可視残存がないか(rc/wxs全件grep)
- [ ] インストール後、言語バーに「hapemos」が表示されるか(実機確認)

## 副作用範囲

- `%LOCALAPPDATA%` のプロファイルディレクトリが `Mozc` → `Hapemos` に変わる
- named eventプレフィックス `mozkey.event.` → `hapemos.event.`
  (両端が同一バイナリから生成されるため相互互換は不要)
- Linux: `~/.mozkey` → `~/.hapemos`(既存辞書は手動移行)
- via側の `data/mozkey/` 参照・`tools/mozkey_*` は本gateの対象外
  (viaリポジトリ側で別途対応)

## 退化経路と rollback

- revertすれば全て旧名に復帰。旧mozkeyが既に登録済みの環境では
  新GUIDのため旧mozkey登録と併存する — 旧側はWindowsの言語設定から
  削除する手順を案内
- GUIDだけ元に戻すような中途半端な戻しは禁止(プロファイル二重化)

## 指摘一覧

- 🔴 push不可: origin(`koyasi777/hapemos-ime`)へのwrite権限がなく、本変更はfork remote追加または権限付与まで upstream push できない(voice-bridgeコミット `015fff1` と同じ滞留経路)
- 🟡 mozkeyインストール済み環境では新旧プロファイルが併存する
  (旧プロファイルの自動削除はしない — ユーザー設定から手動削除を案内)
- 🟡 via側の `tools/mozkey_update_composition_probe.py`・`data/mozkey/` は
  viaリポジトリの対応が別途必要(本gate外)

## 検証計画

- `git grep -n "Mozkey"` でユーザー可視の残存ゼロを確認(実施)
- bazel build の実行可否は環境依存 — 少なくとも rc/wxs/tsf_profile.cc の
  文字列整合をgrep確認 + 変更が条件枝の非Google側のみであることを確認
- 実機: インストール後の言語バー表示名・mozc共存をユーザー確認
