$ErrorActionPreference = "Stop"

$projDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$vsw = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = if (Test-Path $vsw) { & $vsw -latest -products * -property installationPath } else { "D:\VS\item" }
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"

if (-not (Test-Path $vcvars)) {
    throw "Cannot find vcvars64.bat at $vcvars"
}

$outDir = Join-Path $projDir "build"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$sources = @(
    "src\main.cpp",
    "src\common\ai_client.cpp",
    "src\common\card_renderer.cpp",
    "src\games\game_base.cpp",
    "src\games\solitaire.cpp",
    "src\games\spider.cpp",
    "src\games\freecell.cpp",
    "src\games\minesweeper.cpp",
    "src\ui\app_window.cpp"
) | ForEach-Object { "`"$projDir\$_`"" }

$srcArg = $sources -join " "
$outExe = Join-Path $outDir "Win7ClassicGames.exe"
$manifest = Join-Path $projDir "resources\app.manifest"

$cmd = "call `"$vcvars`" >nul && cl /nologo /std:c++20 /O2 /W4 /utf-8 /EHsc /permissive- " +
       "/DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN " +
       "/I`"$projDir\src`" $srcArg " +
       "/Fo`"$outDir\\`" /Fe`"$outExe`" " +
       "/link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:`"$manifest`" " +
       "user32.lib gdi32.lib gdiplus.lib winhttp.lib comctl32.lib dwmapi.lib uxtheme.lib msimg32.lib shlwapi.lib winmm.lib"

Write-Host "Building Win7ClassicGames.exe (MSVC C++20)..." -ForegroundColor Cyan
cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE"
}

# Copy executable to root folder for easy double-click launch
Copy-Item -Force $outExe (Join-Path $projDir "Win7ClassicGames.exe")
Write-Host "Build succeeded: $projDir\Win7ClassicGames.exe" -ForegroundColor Green
