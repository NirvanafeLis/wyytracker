param([string]$OutputPath = "")
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'node_modules'))) {
    Push-Location $PSScriptRoot
    try { npm ci --omit=dev --ignore-scripts --no-audit --no-fund; if ($LASTEXITCODE -ne 0) { throw 'npm ci failed' } }
    finally { Pop-Location }
}
$target = if ($OutputPath) { [System.IO.Path]::GetFullPath($OutputPath) } else { Join-Path (Split-Path $PSScriptRoot -Parent) 'build\aliyun-fc.zip' }
New-Item -ItemType Directory -Path (Split-Path $target -Parent) -Force | Out-Null
$files = @('server.mjs','backend.mjs','package.json','package-lock.json','node_modules') | ForEach-Object { Join-Path $PSScriptRoot $_ }
Compress-Archive -LiteralPath $files -DestinationPath $target -Force
Write-Output $target
