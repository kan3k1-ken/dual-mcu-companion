[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$logPath = Join-Path $root 'artifacts\u5\quality\quality-evidence-contract.log'

if (Test-Path -LiteralPath $logPath) {
    Remove-Item -LiteralPath $logPath -Force
}

& (Join-Path $PSScriptRoot 'Invoke-Quality.ps1') -LogPath $logPath
if ($LASTEXITCODE -ne 0) {
    throw "Quality runner failed with exit code $LASTEXITCODE."
}
if (-not (Test-Path -LiteralPath $logPath)) {
    throw "Quality runner did not create the requested evidence log: $logPath"
}
if ((Get-Item -LiteralPath $logPath).Length -eq 0) {
    throw "Quality runner created an empty evidence log: $logPath"
}
