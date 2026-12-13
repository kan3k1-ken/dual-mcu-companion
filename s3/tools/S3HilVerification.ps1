[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Test-S3HilVerificationEvidence {
    param([Parameter(Mandatory = $true)][string]$ReportPath)
    if (-not (Test-Path -LiteralPath $ReportPath -PathType Leaf)) { return $false }
    try { $report = Get-Content -Raw -LiteralPath $ReportPath | ConvertFrom-Json } catch { return $false }
    if ($report.ok -ne $true) { return $false }
    $projectRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
    $flashSeen = $false
    foreach ($step in @($report.steps)) {
        if ($step.action -ne 'flash') { continue }
        $flashSeen = $true
        $result = $step.result
        if ($null -eq $result -or -not $result.log_path) { return $false }
        $logPath = [string]$result.log_path
        if (-not [IO.Path]::IsPathRooted($logPath)) { $logPath = Join-Path $projectRoot $logPath }
        if (-not (Test-Path -LiteralPath $logPath -PathType Leaf)) { return $false }
        try { $log = Get-Content -Raw -LiteralPath $logPath | ConvertFrom-Json } catch { return $false }
        if ([int]$log.returncode -ne 0) { return $false }
        $stderr = [string]$log.stderr
        if ($stderr -match '(?i)verification failure|verify failed|verify failed') { return $false }
        if ($stderr -notmatch '(?i)\*\* Verify OK \*\*') { return $false }
    }
    return $flashSeen
}
