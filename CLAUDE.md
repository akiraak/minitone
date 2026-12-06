# CLAUDE.md

このファイルは、このリポジトリで作業する Claude Code へのガイダンスです。

## プロジェクトの目的

**sx360（Windows 11）で鳴る音の全部にかけるイコライザーアプリ。アプリ名は MiniTone。**

- アプリ名は **MiniTone**（2026-11-20 にユーザーが決定）。ウィンドウの題、スタートメニュー、「インストールされているアプリ」の表示、インストール先（`C:\Program Files\MiniTone`）、実行ファイル（`MiniTone.exe`）、インストーラ（`MiniTone-<バージョン>-setup.exe`）がこの名前。
  - 内部の名前も `minitone` にそろえた（同じ日）: GitHub のリポジトリ（`akiraak/minitone`）、設定とログのフォルダ（`C:\ProgramData\akiraak-minitone`）、APO の DLL（`minitone_apo.dll`）、開発用のフォルダ（`%LOCALAPPDATA%\akiraak-minitone-dev`）。前の名前は `equalizer`。APO の CLSID は変えていない。
  - WSL のフォルダも `~/minitone` に変えた（project-manager の登録も同じ）。
- 対象は Windows 全体の音（ブラウザ、ゲーム、音楽プレイヤーなど、どのアプリの音にも効く）。特定のアプリの中だけの再生機能ではない。
- sx360 の Windows 側で動く。

## 作り方（2026-11-19 に決定）

- **音の処理は自前の APO（Audio Processing Object）で行う。** APO は Windows の音のエンジン（`audiodg.exe`）に読み込まれる DLL で、出力デバイスごとに登録する。
  - 理由: 使う人がこのアプリだけを入れれば使えるようにするため。Equalizer APO を別に入れてもらう作りは採らない（ユーザーの判断）。
  - Equalizer APO は GPL v2、このリポジトリは MIT。**Equalizer APO のコードは写さない。** 仕組みの参考にとどめる。
  - APO が落ちると Windows 全体の音が止まる。APO の中の処理は小さく保ち、設定の読み込みなど失敗しうる処理は音の処理の経路の外に置く。
  - **APO は C++ で書く**（Microsoft の見本と基底クラスがあるため）。
  - **APO は署名しない。** 読み込ませるために、レジストリの `DisableProtectedAudioDG` を 1 にして Windows の署名の検査を切る（ユーザーが 2026-11-19 に了承。Equalizer APO と同じ方法）。副作用として、保護された音の経路を要求するアプリ（DRM 付きの再生など）が音を出さなくなることがある。README に書いて使う人に知らせる。
  - APO は出力デバイスごとに登録する。新しい出力デバイスは 1 回の登録（管理者の権限）が要る。画面のアプリは、いまの出力デバイスに APO が付いていなければ知らせ、ボタンで登録のスクリプトを管理者として起動する。
  - **APO は MFX の段に入れる。** ドライバの APO が並んでいる値の先頭に CLSID を足す。EFX の段は sx360 の Bluetooth のヘッドホンで効かなかった。MFX は RAW のモードで再生するアプリの音には効かない。
  - デバイスによって、FxProperties の書き方が 2 つある。複数を並べる形（`,13`〜`,15`）なら先頭に足す。APO を 1 つだけ書く古い形（`,5`〜`,7`）しか無いデバイスでは、Windows は並べる形の値を読まない。MFX の `,6` が埋まっていれば MiniTone に置き換え、元の APO は記録して解除のときに戻す（2026-11-20、titan の HDMI と Bluetooth のヘッドホンで確認。ユーザーが選んだ。経緯は `docs/plans/legacy-fx-devices.md`）。
  - 音のエンジンは APO を集約（COM aggregation）して生成する。APO は集約に対応していること。
  - 登録のしかた、実装の決まりの調査結果は `docs/plans/custom-apo.md` にある。
- **画面は Tauri 2（Rust + Web の画面）。** 画面は素の HTML / CSS / JavaScript で書き、Node.js に依存しない。タスクトレイに常駐する。画面は APO に設定（各バンドの値、入り切り）を渡す。
- 比較した方式は `docs/plans/archive/tech-selection.md` にある。

## 機能の要件（決まっているもの）

- 出力デバイスがスピーカーでもヘッドホンでも効く。
- いまアクティブな出力デバイスに自動で効く。アプリでデバイスを選ばせない。
- オリジナルの音に戻せる（イコライザーを切れる）。
- 操作するのは 4 つのツマミ: **Bass、Mid、Treble、Volume**（Treble、Bass、Volume は 2026-11-19、Mid は 2026-11-20 にユーザーが決定）。
  - Treble と Bass は、アンプのトーンコントロールと同じ種類のフィルタ（シェルビング）。
  - Volume は 0〜150%。100% が元の音量。
  - Treble は 5 kHz から上、Bass は 150 Hz から下を ±20 dB（周波数は 2026-11-20 にこの値で確定）。
  - 画面では、MID の名前に小さい字で "(VOICE)" を添える（"MID (VOICE)"。2026-11-20 にユーザーが案 V3 を選んだ。声の聞き取りに効く帯域だと分かるように。名前を VOICE だけにはしない。経緯は `docs/plans/archive/mid-or-voice.md`）。
  - Mid は 2 kHz を中心に ±20 dB（山の形のフィルタ、設定ファイルの `band=2000,増減,0.7`。2026-11-20 にユーザーが「2 kHz で 20 dB」と決定）。声の聞き取りに効く帯域。調べたことと経緯は `docs/plans/archive/three-band-tone.md`。
  - Treble、Mid、Bass を上げると、音がデジタルの上限を超え、APO の後ろにある Windows のリミッターが全体を下げて、音が揺れる（2026-11-19 に確認）。これを防ぐため、APO は上げている帯域の上げ幅を、出力が上限を超えない範囲に自動で抑える（設定の `limit=1`）。全体の音量は下げない。大きい音の場面では上げ幅が減り、小さい音の場面では設定どおり上がる。経緯と試算は `docs/plans/archive/tone-wobble.md`。
- **プリセットは入れない。出力デバイスごとの設定は持たない**（設定は全部のデバイスで共通。2026-11-20 にユーザーが決定）。
- 画面は小さい横長のウィンドウ（654 x 216）。左から、電源の丸い押しボタン（直径 52 px）、BASS、MID、TREBLE、VOLUME。黒いアルミのパネルにオレンジの指針。
  - 電源のボタンの下（"ON" の下）に、小さい RESET のボタン。押すと 4 つのツマミが全部まんなか（0 dB、100%）に戻る。電源の入り切りは変えない。電源の列と BASS の列の間に、彫った溝の形の細い縦線（ウィンドウの上の端と下の端から 8 px ずつ空ける）。2026-11-20 にユーザーが案 K4-2 を選び、そのあと実物を見て縦線の長さを決めた。
  - 横の並び: 電源の区画 78 px（ボタンはまんなか）、縦線 2 px、そのあと縦線とツマミ、ツマミ同士、VOLUME と右の端の空きが全部 22 px（ツマミは 116 px）。ウィンドウの幅は 654 px。
  - 縦の並び: 上に、表示の切り替えの帯（26 px）。その下は、いままでと同じ（上の空き 14 px、ツマミの列、下の空き 12 px）。ウィンドウの高さは 216 px。電源の列は、ウィンドウの高さのまんなか。
  - 2026-11-20 にユーザーが案 L4-5 で幅を 730 → 688 px にし、切り替えの絵を右の端に入れるときに案 U4 にした。同じ日、切り替えをツマミの上に移すときに案 P4-3 で 654 x 216 にした（経緯は `docs/plans/archive/view-switch-top.md`）。
- **表示は 3 つあり、画面で切り替える**（アナログとデジタルは 2026-11-20 にユーザーが決定。曲線の表示は同じ日に足した）。
  - アナログの表示: 4 つのツマミ。
  - デジタルの表示: LED の並んだ横のバーが 4 行。左に名前、右に数字。BASS、MID、TREBLE はまんなか（0 dB）から左右に光り、VOLUME は左から光って 100% を超えた分は明るい色（案 B）。
  - 曲線の表示: イコライザーによくある、横が周波数（20 Hz〜20 kHz）、縦が増減（dB）のグラフ。BASS、MID、TREBLE の 3 つの点を上下に動かす。VOLUME は右のツマミ（2026-11-20 にユーザーが案 H2 を選んだ。経緯は `docs/plans/archive/eq-curve-display.md`）。
    - 線は、実際にかかるフィルタを計算した形（画面の JavaScript で、APO の `Dsp.cpp` と同じ式を計算する）。
    - 線の後ろに LED の棒が 20 本並び、下の端から、その周波数での線の高さまで光る（1 粒 2 dB）。
    - 点の左右の位置は、BASS が 50 Hz、MID が 2 kHz、TREBLE が 12 kHz。BASS と TREBLE は、フィルタの周波数（150 Hz、5 kHz）ではなく、線がほぼ設定の値に届く平らなところに置く。点は設定の値の高さにある。
    - 点はつかんで上下に動かす（点はマウスに付いてくる）。0 dB の線の 3 px 以内は 0 dB になる。ホイール、矢印キー、ダブルクリックで戻るのは、ツマミと同じ。
  - 切り替えは、ツマミの上の帯の右（VOLUME の列の右の端にそろえる）に、丸い枠で囲んで横に並べた 3 つの小さい絵（左からツマミ、バー、曲線）。いまの表示がオレンジ（2026-11-20 にユーザーが案 P4-3 を選んだ。前は、右の端のまんなかに縦に並べていた）。
    - 上の端に出る知らせ（"Not active on … yet."）は、出ている間、切り替えに重なる。
  - どの表示かは、画面のアプリが覚える（WebView の localStorage）。音には関係しないので、設定ファイルには書かない。
  - バーは、押した場所の値になる（2026-11-20 にユーザーが決定。はじめはツマミと同じ「ドラッグした分だけ動く」で作ったが、変えた）。ドラッグするとマウスに付いてくる。まんなかの印の 3 px 以内は、まんなかの値（0 dB、100%）になる。ホイール、矢印キー、ダブルクリックで戻るのは、ツマミと同じ。
- **アプリは重複して起動しない**（2026-12-06 にユーザーが決定）。2 つ目を起動すると、動いている方のウィンドウが前に出る（`tauri-plugin-single-instance`）。画面は設定ファイルを起動時にだけ読み、全部の値をまとめて書くので、2 つ動くと互いの設定を古い値で上書きするため。0.2.2 までの版には、この仕組みが無い。
- 画面のデザインは、ハードウェアのアンプの前面パネル（回すツマミ）の雰囲気にする。特定のメーカーの製品のロゴ、名前、見た目そのものは写さない。

## 経緯

- 2026-11-19 にユーザーが作ると決め、project-manager（`~/project-manager`）でリポジトリを作った。対象（Windows 全体の音）、名前（`equalizer`。2026-11-20 に MiniTone へ変えた）、GitHub で公開することはそのときに決めた。

## 開発環境

- Claude Code は sx360（Windows 11 + WSL2、x64）か spark（Windows 11 on Arm + WSL2、Arm64）の WSL で動く。リポジトリは WSL の `~/minitone`。どちらで動いているかは `hostname`（Windows 側）で確かめる。
- アプリは Windows 側で動くので、動作確認は、Claude Code が動いている PC の Windows 側で行う。WSL から Windows のコマンドを呼ぶときは `cd /mnt/c` してから `powershell.exe` を使う（詳しくは `~/pc-manager/CLAUDE.md` の「Windows ホストでの操作方法」）。
- ビルドは Windows 側のツール（`cargo.exe`、`cargo tauri`、MSVC のビルドツール）で行い、WSL から `powershell.exe` 経由で呼ぶ。WSL からのクロスビルドはしない。
- sx360 の Windows 側に入れてある開発用のツール: Visual Studio の C++ ビルドツール、Windows SDK 10.0.26100（2026-11-19 に winget で入れた）、Rust。ATL は入っていない（APO は ATL を使わずに書いている）。
- spark の Windows 側: Visual Studio の C++ ビルドツール（ARM64 と x64）、Windows SDK 10.0.26100、Rust（`aarch64-pc-windows-msvc` が既定、`x86_64-pc-windows-msvc` も足した）。Tauri の CLI は x64 版をエミュレーションで使う（Arm64 版は ring が clang を要るため。2026-12-01 にユーザーが選んだ）。

## ディレクトリ構成

- `apo/src/` — APO の DLL（C++）。
  - `EqApo.*` — APO の本体。`Dll.cpp` — DLL の入口と登録。
  - `Dsp.*` — 設定の読み取りとフィルタの計算。Windows に依存しない。
  - `SettingsStore.*` — 設定ファイルを見張り、変わったら読み直して APO に配る。
- `apo/test/dsp_test.cpp` — フィルタと設定の読み取りの単体テスト。WSL の g++ でもビルドできる。
- `apo/test/host_test.cpp` — DLL を Windows の音のエンジン無しで読み込み、音のエンジンが行う呼び出しをまねて確かめるテスト。
- `apo/build.ps1` — DLL とテストをビルドし、テストを走らせる。出力は `apo/build/`（Arm64 は `apo/build/arm64/`。コミットしない）。
- `apo/scripts/install-apo.ps1`、`uninstall-apo.ps1` — APO を Windows に登録して出力デバイスに取り付ける／元に戻す。インストーラと画面のアプリも、これを呼ぶ。
- `apo/scripts/detach-default-device.ps1` — 開発用。いまの既定の出力デバイスからだけ APO を外す（「あとからつないだデバイス」の状態を作って、画面の知らせを試すため）。
- `app/src-tauri/` — 画面のアプリ（Tauri 2、Rust）。`settings.rs` が設定ファイルの書式、`devices.rs` がいまの出力デバイスに APO が付いているかの判定と取り付け、`main.rs` がコマンドとタスクトレイ。
- `app/ui/` — 画面（素の HTML / CSS / JavaScript）。4 つのツマミ（または LED のバー、または曲線のグラフ）、入り切りのボタン、RESET、表示の切り替え。
- `app/build.ps1` — 画面のアプリのテストとビルド。
- `app/build-installer.ps1` — 使う人向けのインストーラ（NSIS の `setup.exe`）をビルドする。
- `app/src-tauri/installer-hooks.nsh` — インストーラのフック。インストールの前に、インストーラと違うアーキテクチャの Windows なら止める。インストールの後に `install-apo.ps1 -AllDevices`、アンインストールの前に `uninstall-apo.ps1` を呼ぶ。
- `app/third-party-notices.ps1` — 同梱しているクレートの権利の表記を `app/src-tauri/gen/THIRD-PARTY-NOTICES.txt` に集める。`app/build.ps1` と `app/build-installer.ps1` が呼ぶ。インストーラに同梱する。
- `docs/images/` — README に載せる画面の絵（ツマミ、バー、曲線の 3 枚）。画面のファイルを見せかけの値でヘッドレスの Edge に描かせ（125%）、実物のウィンドウの枠に貼って作った（2026-11-20）。

## 配布（2026-11-20）

- README.md は英語で書く。
- **画面の文（知らせ、トレイのメニュー、エラー）は英語だけ。** 日本語の表示は持たない（2026-11-20 にユーザーが決定。いったん Windows の表示言語で切り替える作りにしたが、やめた）。コードのコメントは日本語のまま。
- 登録と解除のスクリプト（`apo/scripts/*.ps1`）が表示する文は英語（インストーラのログに出て、使う人が読むため）。コメントは日本語のまま。
- **インストーラは署名しない**（2026-11-20 にユーザーが決定）。SmartScreen の警告が出ることは README に書いてある。
- **Windows の起動で自動的に常駐させない**（2026-11-20 にユーザーが決定）。APO は設定ファイルを読むので、アプリが動いていなくても音には効く。
- 対応するのは x64 と Arm64 の Windows 11（Arm64 は 2026-12-01 に足し、spark で確かめた）。インストーラはアーキテクチャごとに別（`MiniTone-<版>-setup.exe` が x64、`MiniTone-<版>-arm64-setup.exe` が Arm64。ユーザーが選んだ）。音のエンジンは自分と同じアーキテクチャの APO しか読み込まないので、どちらのインストーラも、違うアーキテクチャの Windows では最初に止まる。Windows 10 は止めないが、確かめていない。経緯は `docs/plans/arm64-support.md`。
- 画面のアプリは `VCRUNTIME140.dll` に依存しない（Tauri が `static_vcruntime` で静的にリンクする。2026-11-20 に実行ファイルの依存を見て確認）。Visual C++ の再頒布パッケージは要らない。
- インストーラのファイル名にはバージョンを入れる（`MiniTone-0.2.3-setup.exe`、Arm64 は `MiniTone-0.2.3-arm64-setup.exe` の形。2026-11-20 にユーザーが決定。0.1.0 は `MiniTone-setup.exe`。公開済みの 0.2.2 は、同じ中身のままファイル名だけ `MiniTone-0.2.2-setup.exe` に付け替えた）。どの版かが名前で分かるようにするため。アプリ本体の `MiniTone.exe` には入れない。
- バージョンは `app/src-tauri/tauri.conf.json` と `app/src-tauri/Cargo.toml` の 2 か所。`Cargo.lock` の `minitone` の行も手で合わせる（ビルドは `--locked` なので、合っていないと止まる）。
- リリースは、タグ `vX.Y.Z` を push すると GitHub Actions がテストとビルドをして、Releases に下書きを作る。x64 のランナーで、Arm64 のインストーラもクロスビルドする（Arm64 のテストは走らない）。下書きのインストーラを落として確かめてから、公開する（手順は `docs/plans/archive/github-actions.md` の「結果」）。いま公開している版は 0.2.2（2026-11-20）。
- 残りの項目と進み具合は `docs/plans/distribution.md`。

## 設定ファイル

画面と APO は、設定ファイル `C:\ProgramData\akiraak-minitone\config\settings.txt` でやり取りする。画面が書き、APO が読む。APO は 250 ms ごとに更新時刻を見て、変わっていれば再起動なしで反映する。

```
enabled=1
volume=1.25
preamp=0.0
limit=1
lowshelf=150,6.0,0.707
band=2000,2.0,0.7
highshelf=5000,-3.0,0.707
```

- `enabled`: 0 ならオリジナルの音（素通し）。
- `volume`: 音量の倍率（0〜4。1.0 が元の音量、1.5 が 150%、0 が無音）。変えたときは約 10 ms かけてなめらかに動く。
- `preamp`: 全体の音量（dB、±24）。`volume` と掛け合わされる。
- `limit`: 1 なら、上げているフィルタの上げ幅を、出力が上限（0.98）を超えない範囲に自動で抑える。画面はいつも 1 を書く。
- `lowshelf` / `highshelf` / `band`: フィルタ。値は 周波数（Hz）、増減（dB、±24）、Q（0.1〜20）。`lowshelf` は指定の周波数から下、`highshelf` は上をまとめて上げ下げする。`band` は中心の周波数の周りだけ。合わせて 32 個まで。
- ファイルが無い、壊れているときは素通しになる。範囲外の値の行は捨てられる。
- `config` のフォルダは、一般のユーザーが書ける（登録のスクリプトが権限を付ける）。画面は管理者でなくてよい。

## ビルドとテスト

```bash
cd /mnt/c && powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(wslpath -w ~/minitone/apo/build.ps1)" | tr -d '\r'
```

- APO: ビルドのあとにテスト（`dsp_test.exe`、`host_test.exe`）が走る。どちらも最後に `PASS (0 failures)` が出れば成功。
- `apo/build.ps1` と `app/build-installer.ps1` は、ビルドする PC と同じアーキテクチャのものを作る。`-Arch x64` / `-Arch arm64` で選べる。x64 の PC で Arm64 をビルドすると、テストは走らない（Arm64 の PC では x64 のテストもエミュレーションで走る）。
- 画面のアプリは `app/build.ps1` を同じ形で呼ぶ。`cargo test` のあとにリリース版をビルドし、ユーザーの「ダウンロード」フォルダに `MiniTone.exe` を置く。ビルドの出力（`target`）は `%LOCALAPPDATA%\akiraak-minitone-dev` に置く（WSL のフォルダに置くと遅い）。
- インストーラは `app/build-installer.ps1` でビルドする（先に `apo/build.ps1`）。Tauri の CLI（バージョン 2）は、全体には入れず `%LOCALAPPDATA%\akiraak-minitone-dev\tools` に入れてある（全体に入っているのはバージョン 1 で、ほかのプロジェクト用）。できたものは、ユーザーの「ダウンロード」フォルダの `MiniTone-<バージョン>-setup.exe`。
- **ユーザーに実行してもらうファイル（インストーラ、試すための `MiniTone.exe`）は「ダウンロード」フォルダに作る**（2026-11-20、ユーザーの指示）。ビルドの途中のファイル、ツール、開発用の登録のスクリプトは `%LOCALAPPDATA%\akiraak-minitone-dev` のまま。
- **インストーラの実行とアンインストールは、管理者の権限が要り、音の経路を変える。Claude Code は実行せず、ユーザーに実行してもらう。**
- **`HKLM\SOFTWARE\akiraak\MiniTone` は、インストーラ（Tauri の NSIS）がインストール先を覚えるキー。登録と解除のスクリプトは触らない。** 0.1.0 では `install-apo.ps1` がこのキーを消していて、版が上がる上書きインストールで、前の版のアンインストーラが「Error launching installer」で止まった（2026-11-20。0.2.1 で直し、インストーラのフックが値を書き戻す。経緯は `docs/plans/archive/upgrade-uninstall-error.md`）。
- **新しい版を出す前に、前の版が入っている PC で、版が上がる上書きインストール（既定の「アンインストールしてから入れる」）を確かめる。** 同じ版同士の上書きは、アンインストーラを呼ばない別の道を通る。
- インストーラ（NSIS）は 32 bit のプロセス。フックから PowerShell を呼ぶときは、64 bit 版を `Sysnative` 経由で明示する。そうしないと、レジストリの書き込み先が 32 bit 用の場所にずれる。
- Windows 側の Rust は 1.100.0（2026-11-19 に更新）。Tauri 2 のいまのクレートは 1.90 以上を要求する。
- ビルドは、DLL と登録・解除のスクリプトを Windows 側の `%LOCALAPPDATA%\akiraak-minitone-dev` にもそろえて置く。管理者の PowerShell から WSL のフォルダが見えないことがあるため。
- `.ps1` は日本語を含むので、BOM 付きの UTF-8 で保存する（PowerShell 5.1 は BOM が無いと CP932 として読む）。
- **APO の登録と解除（`install-apo.ps1`、`uninstall-apo.ps1`）は管理者の権限が要り、音の経路を変える。Claude Code は実行せず、ユーザーに実行してもらう。** `-DryRun` を付けると何も変えずに行う変更だけを表示するので、これは確認なしで実行してよい。
- APO のログは `C:\ProgramData\akiraak-minitone\minitone_apo.log`。管理者でなくても読める。APO は LocalService の権限で動くので、登録のスクリプトがこのフォルダに書き込みの権限を付ける。

## 注意が必要な操作

次の操作は、実行前に必ずユーザーへ確認すること。

- **Windows の音の設定を変える**（既定の出力デバイス、デバイスの音の効果、音量など）。音が出なくなる、急に大きな音が出ることがある。
- **ドライバや、音の経路に入るソフト（仮想オーディオデバイス、APO など）を Windows に入れる・外す。** 管理者の権限と再起動が要ることがあり、失敗すると音が出なくなる。入れる前に、元に戻す手順を確かめる。
- レジストリの変更、管理者の権限が要る操作。
- 開発用のツールチェーン（Rust、Node.js、.NET SDK、Visual Studio の Build Tools など）を Windows に入れる。

調査（読むだけのコマンド、デバイスの一覧を見るなど）は確認なしで進めてよい。

## Git

- リモートは `git@github.com:akiraak/minitone.git`（公開のリポジトリ）。
- コミットメッセージは日本語で、何を変えたかを 1 行目に書く。
- 秘密情報や、特定の人の環境の情報（ユーザー名、パス、デバイスの固有の ID など）はコミットしない。

## 開発管理画面

タスク・プラン・ファイルの閲覧と編集は project-manager（`http://127.0.0.1:8200`、sx360 では `~/project-manager`）で行う。下のタスク管理ルールは、その Tasks タブと Plans タブの読み方に合わせている。

## タスク管理ルール

- タスクは `TODO.md` で管理する
- **タスクの行は、親項目も含めて必ず `- [ ] 文面` の形で書く。** project-manager の Tasks タブはチェックボックス
  （`[ ]` 未着手 / `[x]` 完了 / `[~]` 進行中 / `[-]` 中止）のある行だけをタスクとして拾う。
  チェックボックスの無い行は直前のタスクのメモ扱いになる
- **`TODO.md` に書くのはタスクだけ。** メモや決定事項は、関係するタスクの下に字下げして付ける。
  プロジェクトとしての決定は `CLAUDE.md` へ、済んだ経緯は `DONE.md` へ書く
- 字下げが親子。Tasks タブはこれをツリーとして表示する
- タスク同士の関係は、そのタスクの下に字下げした **`依存:` / `派生元:` / `関連:`** の行で書く。
  相手のタスクは `「文面」` で、プランや仕様は Markdown リンクで示す
- タスクの期日は、そのタスクの下に字下げした **`期日:`** の行で書く（例: `期日: 2026-11-20`）
- タスクが完了したら `TODO.md` から該当項目を削除し、`DONE.md` に完了日（`YYYY-MM-DD`）を付けて移す
- 新しいタスクが発生したら `TODO.md` の適切なセクションに追加する
- タスクの実施前に `TODO.md` を確認し、優先度の高いものから着手する

## 作業着手ルール

作業（実装・調査いずれも）を始めるときは、コードに手を入れる前に以下を行う。

1. **プランファイルを作成する**: `docs/plans/<task-name>.md` に、目的・背景、対応方針、影響範囲、テスト方針を書く。複数の Phase / Step に分かれる場合はファイル内でも明示する
2. **`TODO.md` の該当項目にプランへのリンクを足す**（例: `[plan](docs/plans/<task-name>.md)`）。無ければ項目を追加する
3. **複数の Phase / Step がある場合は `TODO.md` に子タスクとして追加する**。完了するごとにチェックを入れる
4. **作業完了時**: 親タスクを `DONE.md` に移し、プランを `docs/plans/archive/` に移す
