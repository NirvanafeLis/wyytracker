$ErrorActionPreference='Stop'
$toolset=Get-ChildItem 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC' -Directory | Sort-Object Name -Descending | Where-Object {(Test-Path (Join-Path $_.FullName 'include')) -and (Test-Path (Join-Path $_.FullName 'bin\Hostx64\x64\cl.exe'))} | Select-Object -First 1
$msvc=$toolset.FullName
$sdkRoot='C:\Program Files (x86)\Windows Kits\10'
$sdkVersion=(Get-ChildItem (Join-Path $sdkRoot 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1).Name
$env:INCLUDE="$msvc\include;$sdkRoot\Include\$sdkVersion\ucrt;$sdkRoot\Include\$sdkVersion\shared;$sdkRoot\Include\$sdkVersion\um"
$env:LIB="$msvc\lib\x64;$sdkRoot\Lib\$sdkVersion\um\x64;$sdkRoot\Lib\$sdkVersion\ucrt\x64"
$source=Split-Path $PSScriptRoot -Parent
$taskRoot=Join-Path $source 'build\regressions'
New-Item -ItemType Directory -Force -Path $taskRoot | Out-Null
Push-Location $source
try {. .\build.ps1 -OutputDirectory (Join-Path $taskRoot 'native-build')} finally {Pop-Location}
$objects=@('core','state','config','event','json','logger','upload') | ForEach-Object {Join-Path "$taskRoot\native-build" "$_ .obj".Replace(' ','')}
& "$msvc\bin\Hostx64\x64\cl.exe" /nologo /std:c++17 /utf-8 /MT /EHsc /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I "$source\client\core\include" /I "$source\client\network\include" "$PSScriptRoot\native.cpp" $objects /Fo:"$taskRoot\verify-chain-native.obj" /Fe:"$taskRoot\verify-chain-native.exe" /link user32.lib uiautomationcore.lib ole32.lib oleaut32.lib advapi32.lib
if($LASTEXITCODE -ne 0){throw 'Native chain regression compilation failed'}
Push-Location $taskRoot
try {& "$taskRoot\verify-chain-native.exe";if($LASTEXITCODE -ne 0){throw 'Native chain regression failed'}} finally {Pop-Location}
& "$msvc\bin\Hostx64\x64\cl.exe" /nologo /std:c++17 /utf-8 /MT /EHsc /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I "$source\client\core\include" /I "$source\client\network\include" "$PSScriptRoot\floating.cpp" "$taskRoot\native-build\json.obj" /Fo:"$taskRoot\verify-floating.obj" /Fe:"$taskRoot\verify-floating.exe" /link user32.lib gdi32.lib gdiplus.lib ole32.lib
if($LASTEXITCODE -ne 0){throw 'Floating lyrics regression compilation failed'}
Push-Location $taskRoot
try {& "$taskRoot\verify-floating.exe";if($LASTEXITCODE -ne 0){throw 'Floating lyrics regression failed'}} finally {Pop-Location}

