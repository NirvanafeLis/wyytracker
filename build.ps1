param([string]$OutputDirectory = "")

# Build wyytracker with MSVC (VS 2022 Build Tools) + Windows SDK.
# The installed Build Tools lack vcvarsall.bat, so this script configures the
# environment manually. Usage:
#   powershell -ExecutionPolicy Bypass -File build.ps1

$ErrorActionPreference = "Stop"

$root = $PSScriptRoot
$build = if ($OutputDirectory) { [System.IO.Path]::GetFullPath($OutputDirectory) } else { Join-Path $root "build" }

$msvcRoot = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC"
$sdkRoot  = "C:\Program Files (x86)\Windows Kits\10"

# Pick the newest complete toolset (has bin + include + lib)
$msvcVer = $null
foreach ($d in (Get-ChildItem $msvcRoot -Directory | Sort-Object Name -Descending)) {
    $hasInclude = Test-Path (Join-Path $d.FullName "include")
    $hasCl = Test-Path (Join-Path $d.FullName "bin\Hostx64\x64\cl.exe")
    if ($hasInclude -and $hasCl) { $msvcVer = $d.Name; break }
}
if (-not $msvcVer) { throw "No complete MSVC toolset found under $msvcRoot" }

# Pick the newest installed Windows SDK
$sdkVer = (Get-ChildItem (Join-Path $sdkRoot "Include") -Directory |
    Sort-Object Name -Descending | Select-Object -First 1).Name
if (-not $sdkVer) { throw "No Windows SDK found under $sdkRoot" }

$msvc = Join-Path $msvcRoot $msvcVer
$sdkInc = Join-Path $sdkRoot "Include\$sdkVer"
$sdkLib = Join-Path $sdkRoot "Lib\$sdkVer"

$env:PATH = "$msvc\bin\Hostx64\x64;" + $env:PATH
$env:INCLUDE = "$msvc\include;$sdkInc\ucrt;$sdkInc\shared;$sdkInc\um;$sdkInc\winrt;$sdkInc\cppwinrt"
$env:LIB = "$msvc\lib\x64;$sdkLib\um\x64;$sdkLib\ucrt\x64"

New-Item -ItemType Directory -Path $build -Force | Out-Null

$coreSources = @(
    "client\core\src\core.c",
    "client\core\src\state.c",
    "client\core\src\config.c",
    "client\core\src\event.c",
    "client\core\src\logger.c",
    "client\core\src\scheduler.c",
    "client\core\src\json.c"
)

$netSources = @(
    "client\network\src\http.c",
    "client\network\src\upload.c"
)

$lyricSources = @(
    "client\lyrics\src\lrc_parser.c",
    "client\lyrics\src\lyrics.c",
    "client\lyrics\src\lyrics_provider.c"
)

$include = Join-Path $root "client\core\include"
$netInclude = Join-Path $root "client\network\include"
$lyricInclude = Join-Path $root "client\lyrics\include"
$platform = Join-Path $root "client\platforms\windows"
$resInclude = Join-Path $root "resources"
$webviewInclude = Join-Path $root "vendor\WebView2\include"
$webviewLib = Join-Path $root "vendor\WebView2\lib\x64"
$objects = @()

foreach ($src in $coreSources) {
    $obj = Join-Path $build ([System.IO.Path]::GetFileNameWithoutExtension($src) + ".obj")
    cl /nologo /std:c17 /utf-8 /MT /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I $include `
        /c (Join-Path $root $src) /Fo:$obj
    if ($LASTEXITCODE -ne 0) { throw "cl failed on $src" }
    $objects += $obj
}

foreach ($src in $netSources) {
    $obj = Join-Path $build ([System.IO.Path]::GetFileNameWithoutExtension($src) + ".obj")
    cl /nologo /std:c17 /utf-8 /MT /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I $include /I $netInclude `
        /c (Join-Path $root $src) /Fo:$obj
    if ($LASTEXITCODE -ne 0) { throw "cl failed on $src" }
    $objects += $obj
}

foreach ($src in @("smtc_bridge.cpp", "netease_bridge.cpp")) {
    $obj = Join-Path $build ([System.IO.Path]::GetFileNameWithoutExtension($src) + ".obj")
    cl /nologo /std:c++17 /utf-8 /MT /EHsc /O2 /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS `
        /I $include /I $platform /c (Join-Path $platform $src) /Fo:$obj
    if ($LASTEXITCODE -ne 0) { throw "cl failed on $src" }
    $objects += $obj
}

foreach ($src in $lyricSources) {
    $obj = Join-Path $build ([System.IO.Path]::GetFileNameWithoutExtension($src) + ".obj")
    cl /nologo /std:c17 /utf-8 /MT /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I $include /I $netInclude /I $lyricInclude `
        /c (Join-Path $root $src) /Fo:$obj
    if ($LASTEXITCODE -ne 0) { throw "cl failed on $src" }
    $objects += $obj
}

$mainObj = Join-Path $build "main.obj"
cl /nologo /std:c++17 /utf-8 /MT /EHsc /O2 /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS `
    /I $include /I $netInclude /I $lyricInclude /I $platform /I $resInclude /I $webviewInclude `
    /c (Join-Path $root "client\gui\main.cpp") /Fo:$mainObj
if ($LASTEXITCODE -ne 0) { throw "cl failed on main.cpp" }
$objects += $mainObj

# Compile the icon/version resource
$rcExe = Join-Path $sdkRoot "bin\$sdkVer\x64\rc.exe"
$resFile = Join-Path $build "app.res"
Push-Location (Join-Path $root "resources")
& $rcExe /nologo /fo $resFile "app.rc"
$rcOk = ($LASTEXITCODE -eq 0)
Pop-Location
if (-not $rcOk) { throw "rc failed" }
$objects += $resFile

$exe = Join-Path $build "wyytracker.exe"
cl /nologo $objects /Fe:$exe /link /SUBSYSTEM:WINDOWS "/LIBPATH:$webviewLib" `
    windowsapp.lib winhttp.lib WebView2Loader.dll.lib shell32.lib user32.lib gdi32.lib `
    uiautomationcore.lib ole32.lib oleaut32.lib advapi32.lib ws2_32.lib gdiplus.lib
if ($LASTEXITCODE -ne 0) { throw "link failed" }

# Copy runtime assets next to the exe
Copy-Item (Join-Path $webviewLib "WebView2Loader.dll") $build -Force
$webSrc = Join-Path $root "web"
$webDst = Join-Path $build "web"
New-Item -ItemType Directory -Path $webDst -Force | Out-Null
Copy-Item (Join-Path $webSrc "*") $webDst -Recurse -Force

Write-Host "Built: $exe"
