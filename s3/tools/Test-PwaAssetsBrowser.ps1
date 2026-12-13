[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$test = Join-Path $PSScriptRoot '../tests/pwa_assets_browser.test.cjs'
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    & node --test $test
} else {
    New-Item -ItemType Directory -Force (Split-Path -Parent $LogPath) | Out-Null
    & node --test $test 2>&1 | Tee-Object -FilePath $LogPath
}
if ($LASTEXITCODE -ne 0) { throw 'Production PWA browser-script regression failed.' }
