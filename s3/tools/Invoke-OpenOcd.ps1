[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID,
    [string]$ElfPath = 's3/.pio/build/telesky-esp32-s3-hil-peripherals/firmware.elf'
)
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = 's3-openocd-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') }
Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-openocd' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane s3 -Resource openocd -TaskId $leaseTaskId -RunId $RunId -LockRoot (Join-Path $root 'artifacts\s3\locks') -FailFast
try {
$diagnostics = Join-Path $PSScriptRoot '..\..\tools\Invoke-S3OpenOcdDiagnostics.ps1'
& $diagnostics -AllowHardware:$AllowHardware -RunId $RunId -ElfPath $ElfPath -BuildRoot 's3/.pio/build' -ArtifactRoot 'artifacts/s3/hardware'
exit $LASTEXITCODE
}
finally { Exit-WorkspaceLease -Lease $lease }
