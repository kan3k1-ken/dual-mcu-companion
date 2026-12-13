[CmdletBinding()]
param(
    [string]$LogDirectory
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$taskRoot = Join-Path $integrationRoot 'artifacts\u5\cota-image-install-owner-20260917'
if ([string]::IsNullOrWhiteSpace($LogDirectory)) {
    $LogDirectory = Join-Path $taskRoot 'fast-check'
} elseif (-not [IO.Path]::IsPathRooted($LogDirectory)) {
    $LogDirectory = Join-Path $integrationRoot $LogDirectory
}
New-Item -ItemType Directory -Force -Path $LogDirectory | Out-Null

$powerShell = (Get-Command powershell.exe -ErrorAction Stop).Source
$checks = @(
    @{ Name = 'image-install'; Script = Join-Path $PSScriptRoot 'Test-CotaImageInstall.ps1' },
    @{ Name = 'runtime'; Script = Join-Path $PSScriptRoot 'Test-CotaRuntime.ps1' }
)

$running = foreach ($check in $checks) {
    $stdout = Join-Path $LogDirectory ($check.Name + '.stdout.log')
    $stderr = Join-Path $LogDirectory ($check.Name + '.stderr.log')
    Remove-Item -Force -ErrorAction SilentlyContinue -LiteralPath $stdout, $stderr
    [pscustomobject]@{
        Name = $check.Name
        Stdout = $stdout
        Stderr = $stderr
        Process = Start-Process -FilePath $powerShell -NoNewWindow -PassThru `
            -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $check.Script) `
            -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    }
}

$running.Process | Wait-Process
foreach ($check in $running) {
    if (Test-Path -LiteralPath $check.Stdout) {
        Get-Content -LiteralPath $check.Stdout
    }
    if (Test-Path -LiteralPath $check.Stderr) {
        Get-Content -LiteralPath $check.Stderr
    }
    if ($check.Process.ExitCode -ne 0) {
        throw "U5 COTA fast check '$($check.Name)' failed with exit code $($check.Process.ExitCode)."
    }
}
