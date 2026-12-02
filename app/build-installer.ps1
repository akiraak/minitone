# 使う人向けのインストーラ（setup.exe）をビルドする。Windows 側の PowerShell で動かす。
# 先に apo\build.ps1 で、同じアーキテクチャの APO の DLL をビルドしておくこと（インストーラに同梱する）。
# -Arch x64 | arm64。省略したら、ビルドする PC と同じ。インストーラはアーキテクチャごとに別。
#
# 要るもの: Tauri の CLI（バージョン 2）。全体には入れず、作業フォルダに入れてある:
#   cargo install tauri-cli --version "^2" --locked --root "$env:LOCALAPPDATA\akiraak-minitone-dev\tools"
# Arm64 の PC では、CLI の依存（ring）が clang を要るので、x64 版を入れてエミュレーションで使う:
#   rustup target add x86_64-pc-windows-msvc
#   上のコマンドに --target x86_64-pc-windows-msvc を足す
# NSIS 本体は、Tauri の CLI が初回に %LOCALAPPDATA%\tauri へ取ってくる。
#
# 出力: ユーザーの「ダウンロード」フォルダの MiniTone-<バージョン>-setup.exe（x64）、
#       MiniTone-<バージョン>-arm64-setup.exe（arm64）
param(
    [ValidateSet('x64', 'arm64')]
    [string] $Arch
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.Encoding]::UTF8

# 実行して試すファイル（インストーラ、画面のアプリ）は、ユーザーの「ダウンロード」フォルダに置く。
# エクスプローラーからすぐ開ける場所にするため。場所を移している場合に備えて、Windows に尋ねる。
function Get-DownloadsFolder {
    try {
        $path = (New-Object -ComObject Shell.Application).NameSpace('shell:Downloads').Self.Path
        if ($path -and (Test-Path $path)) { return $path }
    } catch { }
    return (Join-Path $env:USERPROFILE 'Downloads')
}

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$stage = Join-Path $env:LOCALAPPDATA 'akiraak-minitone-dev'
$target = Join-Path $stage 'target'
$tauri = Join-Path $stage 'tools\bin\cargo-tauri.exe'
if (-not (Test-Path $tauri)) { throw "Tauri の CLI が無い: $tauri（このファイルの先頭のコマンドで入れる）" }

$hostArch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' }
if (-not $Arch) { $Arch = $hostArch }
$triple = @{ 'x64' = 'x86_64-pc-windows-msvc'; 'arm64' = 'aarch64-pc-windows-msvc' }[$Arch]

# 同梱する DLL。x64 は tauri.conf.json に書いてあるもの。arm64 は --config で差し替える
# （tauri.conf.json に重ねる書き方。null の項目は消える）。
$dllRel = if ($Arch -eq 'x64') { 'apo\build\minitone_apo.dll' } else { "apo\build\$Arch\minitone_apo.dll" }
$dll = Join-Path (Split-Path -Parent $root) $dllRel
if (-not (Test-Path $dll)) { throw "APO の DLL が無い: $dll（先に apo\build.ps1 -Arch $Arch を実行する）" }
$configArg = ''
if ($Arch -ne 'x64') {
    $override = Join-Path $env:TEMP "minitone_tauri_$Arch.json"
    $resources = [ordered]@{
        '../../apo/build/minitone_apo.dll' = $null
        "../../apo/build/$Arch/minitone_apo.dll" = 'apo/minitone_apo.dll'
    }
    @{ bundle = @{ resources = $resources } } | ConvertTo-Json -Depth 5 | Set-Content -Path $override -Encoding ASCII
    $configArg = "--config `"$override`""
}

# 同梱しているクレートの権利の表記を集める（インストーラに入れる。ビルドは、このファイルがあることを確かめる）。
& (Join-Path $root 'third-party-notices.ps1')

# cmd は UNC パス（WSL のフォルダ）をカレントにできないので、pushd で一時的にドライブを割り当てる。
$bat = Join-Path $env:TEMP 'minitone_installer_build.bat'
$lines = @(
    '@echo off',
    "pushd `"$root\src-tauri`" || exit /b 1",
    "set CARGO_TARGET_DIR=$target",
    "`"$tauri`" tauri build --bundles nsis --target $triple $configArg",
    'set RESULT=%ERRORLEVEL%',
    'popd',
    'exit /b %RESULT%'
)
Set-Content -Path $bat -Value $lines -Encoding ASCII
cmd.exe /d /c $bat
$exit = $LASTEXITCODE
Remove-Item $bat -ErrorAction SilentlyContinue
if ($exit -ne 0) { throw "インストーラのビルドに失敗した（exit=$exit）。" }

$setup = Get-ChildItem (Join-Path $target "$triple\release\bundle\nsis") -Filter '*-setup.exe' |
    Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $setup) { throw 'できたはずのインストーラが見つからない。' }
# ファイル名にバージョンを入れる（MiniTone-0.2.3-setup.exe）。どの版かが名前で分かるように。
# arm64 は -arm64 を足す（MiniTone-0.2.3-arm64-setup.exe）。x64 は今までの名前のまま。
$version = (Get-Content (Join-Path $PSScriptRoot 'src-tauri\tauri.conf.json') -Raw -Encoding UTF8 | ConvertFrom-Json).version
$suffix = if ($Arch -eq 'x64') { '' } else { "-$Arch" }
$out = Join-Path (Get-DownloadsFolder) "MiniTone-$version$suffix-setup.exe"
Copy-Item $setup.FullName $out -Force
Get-Item $out | ForEach-Object { '{0} ({1} bytes)' -f $_.FullName, $_.Length }
