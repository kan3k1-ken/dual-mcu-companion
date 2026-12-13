[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$defaultRoot = 'D:\EmbeddedDev'
$configuredRoot = [Environment]::GetEnvironmentVariable('EMBEDDED_DEV_ROOT', 'Process')
$candidateRoot = if ([string]::IsNullOrWhiteSpace($configuredRoot)) { $defaultRoot } else { $configuredRoot }
$environmentRoot = [IO.Path]::GetFullPath($candidateRoot).TrimEnd('\')

foreach ($requiredDirectory in @('tools', 'project-template')) {
    if (-not (Test-Path -LiteralPath (Join-Path $environmentRoot $requiredDirectory) -PathType Container)) {
        throw "Embedded environment root is incomplete: $environmentRoot (missing $requiredDirectory)"
    }
}

Write-Output $environmentRoot
