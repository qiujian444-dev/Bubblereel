# 大肥鱼录屏 — 一键构建脚本（无需安装 Visual Studio IDE，只需 Build Tools 2022）
param([switch]$DebugInfo, [switch]$NoEngine, [switch]$Release)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "找不到 vcvars64.bat: $vcvars" }

# 1) FFmpeg payload (skip if already generated)
$infoH = Join-Path $root 'src\payload_info.h'
$payload = Join-Path $root 'build\ffmpeg_payload.lzma'
if (-not $NoEngine -or -not (Test-Path $infoH) -or -not (Test-Path $payload)) {
    Write-Host '[1/4] 准备内置 FFmpeg 压缩载荷…' -ForegroundColor Cyan
    $py = 'C:\dev-env\python-3.12\python.exe'
    if (-not (Test-Path $py)) { $py = 'python' }
    & $py (Join-Path $root 'tools\embed_ffmpeg.py')
    if ($LASTEXITCODE -ne 0) { throw 'FFmpeg 载荷生成失败' }
}

# 2) Configure MSVC + Windows SDK toolchain directly (no vcvars needed; robust on non-English paths)
Write-Host '[2/4] 配置 MSVC x64 编译环境…' -ForegroundColor Cyan
$vsRoot = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
$msvcRoot = Join-Path $vsRoot 'VC\Tools\MSVC'
if (-not (Test-Path $msvcRoot)) { throw "找不到 MSVC 工具目录: $msvcRoot" }
$msvcVer = (Get-ChildItem $msvcRoot -Directory | Sort-Object Name -Descending | Select-Object -First 1).Name
$msvc = Join-Path $msvcRoot $msvcVer
$sdkRoot = 'C:\Program Files (x86)\Windows Kits\10'
$sdkVer = (Get-ChildItem (Join-Path $sdkRoot 'Include') -Directory | Where-Object { $_.Name -match '^10\.' } | Sort-Object Name -Descending | Select-Object -First 1).Name
$sdk = $sdkRoot
$env:PATH = (Join-Path $msvc 'bin\Hostx64\x64') + ';' + (Join-Path $sdkRoot ("bin\" + $sdkVer + "\x64")) + ';' + $env:PATH
$env:INCLUDE = (Join-Path $msvc 'include') + ';' + (Join-Path $sdkRoot ("Include\" + $sdkVer + "\ucrt")) + ';' + (Join-Path $sdkRoot ("Include\" + $sdkVer + "\shared")) + ';' + (Join-Path $sdkRoot ("Include\" + $sdkVer + "\um")) + ';' + (Join-Path $sdkRoot ("Include\" + $sdkVer + "\winrt")) + ';' + (Join-Path $sdkRoot ("Include\" + $sdkVer + "\cppwinrt"))
$env:LIB = (Join-Path $msvc 'lib\x64') + ';' + (Join-Path $sdkRoot ("Lib\" + $sdkVer + "\ucrt\x64")) + ';' + (Join-Path $sdkRoot ("Lib\" + $sdkVer + "\um\x64"))
$cl = Get-Command cl.exe -ErrorAction SilentlyContinue
if (-not $cl) { throw 'cl.exe 未找到' }

$objDir = Join-Path $root 'build\obj'
$distDir = Join-Path $root 'dist'
New-Item -ItemType Directory -Force -Path $objDir, $distDir | Out-Null

# 3) Resource + compile
Write-Host '[3/4] 编译资源与源码…' -ForegroundColor Cyan
Push-Location (Join-Path $root 'src')
& rc.exe /nologo /fo (Join-Path $root 'build\app.res') app.rc
if ($LASTEXITCODE -ne 0) { Pop-Location; throw 'rc.exe 失败' }
Pop-Location

$winrtInc = Join-Path $sdkRoot ("Include\" + $sdkVer + "winrt")
$includes = @('/I', (Join-Path $root 'src'))
if (Test-Path $winrtInc) { $includes += @('/I', $winrtInc) }
$cppFlags = @('/nologo','/c','/std:c++17','/utf-8','/EHsc','/MT','/O2','/GL','/Gy','/Gw','/W3','/DUNICODE','/D_UNICODE','/D_WIN32_WINNT=0x0A00','/DWINVER=0x0A00','/D_CRT_SECURE_NO_WARNINGS','/Zc:__cplusplus') + $includes
$cSources = @('common.cpp','config.cpp','process.cpp','ffmpeg_embed.cpp','audio.cpp','capture.cpp','session.cpp','compress.cpp','ui.cpp','main.cpp')
$objs = @()
foreach ($src in $cSources) {
    $obj = Join-Path $objDir ([IO.Path]::ChangeExtension($src, '.obj'))
    $objs += $obj
    if ($DebugInfo) { Write-Host "  cl $src" }
    $srcPath = Join-Path $root ("src\" + $src)
    $out = & cl.exe @cppFlags ("/Fo" + $obj) $srcPath 2>&1
    if ($LASTEXITCODE -ne 0) { $out | ForEach-Object { Write-Host $_ }; throw "编译失败: $src" }
    # show warnings (if any) but stay quiet on clean files
    $out | Where-Object { $_ -match 'warning|error' } | ForEach-Object { Write-Host "    $_" -ForegroundColor Yellow }
}
# LZMA SDK decoder (C)
$lzObj = Join-Path $objDir 'LzmaDec.obj'
$lzFlags = @('/nologo','/c','/TC','/MT','/O2','/W0','/D_CRT_SECURE_NO_WARNINGS','/DUNICODE','/D_UNICODE')
$out = & cl.exe @lzFlags ("/Fo" + $lzObj) (Join-Path $root 'src\third_party\lzma\LzmaDec.c') 2>&1
if ($LASTEXITCODE -ne 0) { $out | ForEach-Object { Write-Host $_ }; throw '编译 LzmaDec.c 失败' }
$objs += $lzObj

# 4) Link
Write-Host '[4/4] 链接单文件绿色 exe…' -ForegroundColor Cyan
$outExe = Join-Path $distDir '大肥鱼录屏.exe'
$libs = @('user32.lib','gdi32.lib','gdiplus.lib','ole32.lib','oleaut32.lib','shell32.lib','shlwapi.lib','dwmapi.lib','d3d11.lib','dxgi.lib','winmm.lib','bcrypt.lib','windowsapp.lib','advapi32.lib','comdlg32.lib','uxtheme.lib','msimg32.lib','msvcprt.lib','libcpmt.lib','libcmt.lib','oldnames.lib','kernel32.lib')
$linkArgs = @('/nologo','/LTCG','/OPT:REF','/OPT:ICF','/MANIFEST:NO','/SUBSYSTEM:WINDOWS','/ENTRY:wWinMainCRTStartup',("/OUT:" + $outExe)) + $objs + @((Join-Path $root 'build\app.res')) + $libs
$out = & link.exe @linkArgs 2>&1
if ($LASTEXITCODE -ne 0) { $out | ForEach-Object { Write-Host $_ }; throw '链接失败' }
if ($out) { $out | Where-Object { $_ -match 'warning|error' } | ForEach-Object { Write-Host "    $_" -ForegroundColor Yellow } }
$fi = Get-Item $outExe
Write-Host ("构建成功: {0}  ({1:N2} MB)" -f $fi.FullName, ($fi.Length / 1MB)) -ForegroundColor Green

# Optional: publish the just-linked exe to release/ under its download name.
if ($Release) {
    & (Join-Path $root 'tools\publish_release.ps1') -Exe $outExe
}
