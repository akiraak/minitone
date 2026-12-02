# Arm64 の Windows に対応する

## 目的・背景

- spark（Windows 11 on Arm、ARM64）に MiniTone を入れたい（2026-12-01、ユーザー）。
- いまのインストーラは x64 だけ。Arm64 の Windows では音のエンジン（`audiodg.exe`）が ARM64 で動き、x64 の APO の DLL を読み込めないので、インストーラの最初で止めている。
- 2026-12-01 に分かったこと: この WSL（Claude Code）は sx360 ではなく spark の上で動いている。spark には Visual Studio の ARM64 の C++ ビルドツールと、Rust の `aarch64-pc-windows-msvc`（既定）がある。Tauri の CLI と `%LOCALAPPDATA%\akiraak-minitone-dev` はまだ無い。

## 対応方針（ユーザーがおすすめの案を選んだ）

- **アーキテクチャごとに別のインストーラにする。** x64 は今までどおり `MiniTone-<版>-setup.exe`、Arm64 は `MiniTone-<版>-arm64-setup.exe`。Tauri の NSIS は 1 つのインストーラに 1 つのアーキテクチャしか入れられないため。
- 中身（画面のアプリ、APO の DLL）は、両方ともそのアーキテクチャのネイティブ。

## Step

1. `apo/build.ps1` に `-Arch x64|arm64` を足す（省略したら、ビルドする PC と同じ）。出力は x64 が `apo\build\`、arm64 が `apo\build\arm64\`。テストは、その PC で動かせるときに走らせる（x64 の PC では arm64 のテストは動かない。arm64 の PC では x64 もエミュレーションで動く）。
2. `app/build-installer.ps1` に `-Arch` を足す。`--target` を付けてビルドし、arm64 では `--config` で同梱する DLL を `apo\build\arm64\` のものに替える。
3. `installer-hooks.nsh`: 止める条件をアーキテクチャで分ける（x64 のインストーラは Arm で、arm64 のインストーラは Arm 以外で止める）。
4. spark で APO（arm64）をビルドしてテストする。Tauri の CLI を入れて（ユーザーに確認）、arm64 のインストーラをビルドする。
5. ユーザーが spark でインストールし、音とツマミを確かめる。解除して戻ることも確かめる。
6. README、CLAUDE.md を直す。リリースのワークフローに arm64 のインストーラを足す（GitHub の `windows-11-arm` のランナー）。

## 影響範囲

- `apo/build.ps1`、`app/build-installer.ps1`、`app/src-tauri/installer-hooks.nsh`、`.github/workflows/release.yml`、README.md、CLAUDE.md。
- 登録と解除のスクリプトは、64 bit の PowerShell（Arm では ARM64 の PowerShell）から `System32\regsvr32.exe` を呼ぶので、そのまま ARM64 の DLL を登録できる見込み。インストーラ（32 bit の x86）から `Sysnative` で呼ぶのも、Arm64 の Windows で同じように効く。

## テスト方針

- spark で `apo/build.ps1`（arm64）の `dsp_test`、`host_test` が PASS すること。x64 も spark で（エミュレーションで）ビルドしてテストする。
- 生成された NSIS のスクリプトで、アーキテクチャの判定が想定どおりに入っていること。
- spark でユーザーがインストールして、音、ツマミ、電源、知らせを確かめる。`DisableProtectedAudioDG` が Arm の Windows でも効くかは、ここで初めて分かる。効かなかったときは、アンインストール（または `uninstall-apo.ps1`）で元に戻す。
