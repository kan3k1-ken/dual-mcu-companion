[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$buildWrapper = Get-Content (Join-Path $PSScriptRoot 'Invoke-Build.ps1') -Raw

if ($buildWrapper -match 'Remove-Item -LiteralPath \$buildRoot -Recurse -Force') {
    throw 'The U5 build wrapper must not delete its fixed build root because another terminal may use that directory as its current directory.'
}
if ($buildWrapper -notmatch 'Get-ChildItem -LiteralPath \$buildRoot -Force' -or
    $buildWrapper -notmatch 'Remove-Item -Recurse -Force') {
    throw 'The U5 build wrapper must clean the contents of its fixed build root before configuring CMake.'
}
if ($buildWrapper -match '\$output\s*=\s*@\(') {
    throw 'The U5 build wrapper must stream compiler output to its log instead of retaining the complete build transcript in memory.'
}
if ($buildWrapper -notmatch 'Tee-Object -FilePath \$LogPath') {
    throw 'The U5 build wrapper must write compiler output to its log as it is produced.'
}

Write-Host 'PASS: U5 build wrapper preserves the fixed build-root directory.'
