[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$qualityWrapper = Get-Content (Join-Path $PSScriptRoot 'Invoke-Quality.ps1') -Raw

if ($qualityWrapper -match '\$output\s*=\s*&') {
    throw 'The U5 quality wrapper must stream checker output instead of retaining the complete transcript in memory.'
}
if ($qualityWrapper -notmatch 'Tee-Object -FilePath \$LogPath -Append') {
    throw 'The U5 quality wrapper must append checker output to its log as it is produced.'
}
if ($qualityWrapper -match '& \$runner\s+-ProjectRoot') {
    throw 'The U5 quality wrapper must not invoke the exit-based shared runner in-process.'
}
if ($qualityWrapper -notmatch '\$qualityCommand\s*=.*-SourceRoots @\(') {
    throw 'The U5 quality wrapper must preserve its full source-root array in the child command.'
}
if ($qualityWrapper -notmatch '& \$powershell\s+-NoProfile\s+-ExecutionPolicy Bypass\s+-Command \$qualityCommand') {
    throw 'The U5 quality wrapper must isolate the shared runner in a child PowerShell command process.'
}
if ($qualityWrapper -notmatch '"exitCode=\$code" \| Add-Content') {
    throw 'The U5 quality wrapper must record the child runner exit code in the U5 evidence log.'
}

Write-Host 'PASS: U5 quality wrapper streams checker output.'
