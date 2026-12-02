# APO の DLL をビルドする。Windows 側の PowerShell で動かす。
# 要るもの: Visual Studio の C++ ビルドツール（arm64 には ARM64 用のもの）、Windows SDK。
# -Arch x64 | arm64。省略したら、ビルドする PC と同じ。
# 出力: x64 は apo\build\minitone_apo.dll、arm64 は apo\build\arm64\minitone_apo.dll。
# ビルドのあと、テスト（apo\test\dsp_test.cpp、host_test.cpp）も走らせる（その PC で動かせるとき）。
param(
    [ValidateSet('x64', 'arm64')]
    [string] $Arch
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.Encoding]::UTF8

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe が見つからない。Visual Studio の C++ ビルドツールを入れること。' }

# ビルドする PC のアーキテクチャ。WSL から呼んでも、Arm の Windows ではネイティブの PowerShell が動く。
$hostArch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' }
if (-not $Arch) { $Arch = $hostArch }
$component = if ($Arch -eq 'arm64') { 'Microsoft.VisualStudio.Component.VC.Tools.ARM64' } else { 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64' }
$vs = & $vswhere -latest -products * -requires $component -property installationPath
if (-not $vs) { throw "C++ ビルドツール（$Arch）の入った Visual Studio が見つからない。" }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'
# vcvarsall の引数は「ビルドする PC_作るもの」。同じなら 1 つ。
$vcArch = @{ 'x64' = 'x64'; 'arm64' = 'arm64' }
$vcvarsArg = if ($hostArch -eq $Arch) { $vcArch[$Arch] } else { "$($vcArch[$hostArch])_$($vcArch[$Arch])" }
# x64 の PC では arm64 の実行ファイルは動かない。arm64 の PC では x64 もエミュレーションで動く。
$runTests = -not ($hostArch -eq 'x64' -and $Arch -eq 'arm64')
$out = if ($Arch -eq 'x64') { 'build' } else { "build\$Arch" }

$flags = '/nologo /std:c++17 /O2 /MT /W4 /WX /EHs-c- /GR- /utf-8 /DUNICODE /D_UNICODE /DNDEBUG /LD'
$sources = 'src\EqApo.cpp src\Dll.cpp src\Dsp.cpp src\SettingsStore.cpp'
$link = "/link /DEF:src\minitone_apo.def /MANIFEST:NO /NODEFAULTLIB:atls.lib /OUT:$out\minitone_apo.dll /IMPLIB:$out\minitone_apo.lib " +
        'audiobaseprocessingobject.lib audiomediatypecrt.lib audioeng.lib legacy_stdio_definitions.lib ole32.lib advapi32.lib uuid.lib'

# DLL を音のエンジン無しで読み込んで確かめるテスト。ビルドのたびに走らせる。
$testFlags = '/nologo /std:c++17 /O2 /MT /W4 /WX /EHs-c- /GR- /utf-8 /DUNICODE /D_UNICODE'
$testLink = '/link /NODEFAULTLIB:atls.lib audiomediatypecrt.lib audioeng.lib legacy_stdio_definitions.lib ole32.lib uuid.lib advapi32.lib'

# cmd は UNC パス（WSL のフォルダ）をカレントにできないので、pushd で一時的にドライブを割り当てる。
# 引用符の扱いを避けるため、一時のバッチファイルに書いて実行する。
$bat = Join-Path $env:TEMP 'minitone_apo_build.bat'
$lines = @(
    '@echo off',
    "call `"$vcvars`" $vcvarsArg >nul || exit /b 1",
    "pushd `"$root`" || exit /b 1",
    "if not exist $out mkdir $out",
    "cl $flags /Fo$out\ $sources $link || (popd & exit /b 1)",
    "if not exist $out\dsp mkdir $out\dsp",
    "cl $testFlags /Fo$out\dsp\ /Fe$out\dsp_test.exe test\dsp_test.cpp src\Dsp.cpp || (popd & exit /b 1)",
    "cl $testFlags /Fo$out\ /Fe$out\host_test.exe test\host_test.cpp $testLink || (popd & exit /b 1)"
)
if ($runTests) {
    $lines += @(
        "$out\dsp_test.exe || (popd & exit /b 1)",
        "$out\host_test.exe $out\minitone_apo.dll || (popd & exit /b 1)"
    )
}
$lines += @(
    'popd',
    'exit /b 0'
)
Set-Content -Path $bat -Value $lines -Encoding ASCII
cmd.exe /d /c $bat
$exit = $LASTEXITCODE
Remove-Item $bat -ErrorAction SilentlyContinue
if ($exit -ne 0) { throw "ビルドかテストに失敗した（exit=$exit）。" }

if (-not $runTests) { "テストは走らせていない（$Arch の実行ファイルは、この PC では動かない）。" }
Get-Item (Join-Path $root "$out\minitone_apo.dll") | ForEach-Object { '{0} ({1}, {2} bytes)' -f $_.Name, $Arch, $_.Length }

# 管理者の PowerShell から WSL のフォルダが見えないことがあるので、
# DLL と登録・解除のスクリプトを Windows 側のフォルダにもそろえて置く。
# この PC で使えるのは、この PC と同じアーキテクチャの DLL だけ。違うものは置かない。
$stage = Join-Path $env:LOCALAPPDATA 'akiraak-minitone-dev'
New-Item -ItemType Directory -Force -Path $stage | Out-Null
if ($Arch -ne $hostArch) { return }
Copy-Item (Join-Path $root "$out\minitone_apo.dll") $stage -Force
Copy-Item (Join-Path $root 'scripts\*.ps1') $stage -Force
"登録用の一式: $stage"

