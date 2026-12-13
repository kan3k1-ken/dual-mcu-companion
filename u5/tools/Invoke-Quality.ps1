[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'
Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) { 'u5-quality-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') } else { $env:EMBEDDED_VERIFICATION_RUN_ID }
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'u5-direct-quality' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane u5 -Resource quality -TaskId $leaseTaskId -RunId $leaseRunId -LockRoot (Join-Path $integrationRoot 'artifacts\u5\locks') -FailFast
try {
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $integrationRoot 'artifacts\u5\quality\latest.log' }
elseif (-not [IO.Path]::IsPathRooted($LogPath)) { $LogPath = Join-Path $integrationRoot $LogPath }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
$environmentRoot = (& (Join-Path $integrationRoot 'tools\Resolve-EmbeddedEnvironment.ps1')).Trim()
$runner = Join-Path $environmentRoot 'tools\Invoke-CQuality.ps1'
$powershell = (& (Join-Path $environmentRoot 'tools\Get-EmbeddedPowerShellPath.ps1')).Trim()
if (-not (Test-Path -LiteralPath $runner -PathType Leaf)) { throw "Shared quality implementation missing: $runner" }
$compileCommands = Join-Path $integrationRoot 'u5\target\artifacts\build\compile_commands.json'
if (-not (Test-Path -LiteralPath $compileCommands -PathType Leaf)) {
    $compileCommands = Join-Path $integrationRoot 'artifacts\u5\quality\empty-compile-commands.json'
    '[]' | Set-Content -Encoding utf8 -LiteralPath $compileCommands
}
# CubeCLT's newlib stdatomic.h expects the C99 limit typedefs to have already
# been declared.  GCC supplies that context while compiling, but clang-tidy
# parses the cross command independently and otherwise reports toolchain
# header errors (for example, unknown uint_least32_t).  Keep the production
# compile database untouched and add the required standard header only to a
# quality-owned copy consumed by clang-tidy.
$tidyCompileCommands = Join-Path $integrationRoot 'artifacts\u5\quality\compile_commands.json'
try {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $tidyCompileCommands) | Out-Null
    $entries = @(Get-Content -Raw -LiteralPath $compileCommands | ConvertFrom-Json)
    $stdintHeaderPath = $null
    $compilerEntry = $entries | Where-Object {
        $commandProperty = $_.PSObject.Properties['command']
        $null -ne $commandProperty -and
            [string]$commandProperty.Value -match '(?i)arm-none-eabi-gcc\.exe'
    } | Select-Object -First 1
    if ($null -ne $compilerEntry) {
        $compilerMatch = [regex]::Match([string]$compilerEntry.command,
                                         '(?i)(?<compiler>[A-Za-z]:\\[^\"]*arm-none-eabi-gcc\.exe)')
        if ($compilerMatch.Success) {
            $toolchainRoot = Split-Path (Split-Path $compilerMatch.Groups['compiler'].Value -Parent) -Parent
            $candidateHeader = Join-Path $toolchainRoot 'arm-none-eabi\include\stdint.h'
            if (Test-Path -LiteralPath $candidateHeader -PathType Leaf) {
                $stdintHeaderPath = (Get-Item -LiteralPath $candidateHeader).FullName
            }
        }
    }
    if ([string]::IsNullOrWhiteSpace($stdintHeaderPath)) {
        $compilerCommand = Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($null -ne $compilerCommand) {
            $toolchainRoot = Split-Path (Split-Path $compilerCommand.Source -Parent) -Parent
            $candidateHeader = Join-Path $toolchainRoot 'arm-none-eabi\include\stdint.h'
            if (Test-Path -LiteralPath $candidateHeader -PathType Leaf) {
                $stdintHeaderPath = (Get-Item -LiteralPath $candidateHeader).FullName
            }
        }
    }
    $stdintInclude = if ([string]::IsNullOrWhiteSpace($stdintHeaderPath)) {
        '-include stdint.h'
    } else {
        '-include "' + $stdintHeaderPath + '"'
    }
    $tidyEntries = @($entries | ForEach-Object {
        $entry = $_ | ConvertTo-Json -Depth 10 | ConvertFrom-Json
        $commandProperty = $entry.PSObject.Properties['command']
        $argumentsProperty = $entry.PSObject.Properties['arguments']
        if ($null -ne $commandProperty -and
            -not [string]::IsNullOrWhiteSpace([string]$entry.command)) {
            $entry.command = [string]$entry.command + ' ' + $stdintInclude
        } elseif ($null -ne $argumentsProperty) {
            $entry.arguments = @('-include', $stdintHeaderPath) + @($entry.arguments)
        }
        $entry
    })
    ($tidyEntries | ConvertTo-Json -Depth 10) | Set-Content -Encoding utf8 -LiteralPath $tidyCompileCommands
    $compileCommands = $tidyCompileCommands
} catch {
    Write-Warning "Unable to prepare clang-tidy compile database; using original: $($_.Exception.Message)"
}
@(
    "runner=$runner"
    "projectRoot=$integrationRoot"
    "startedUtc=$((Get-Date).ToUniversalTime().ToString('o'))"
) | Set-Content -Encoding utf8 -LiteralPath $LogPath
$escapedRunner = $runner.Replace("'", "''")
$escapedProjectRoot = $integrationRoot.Replace("'", "''")
$escapedCompileCommands = $compileCommands.Replace("'", "''")
$qualityCommand = "& '$escapedRunner' -ProjectRoot '$escapedProjectRoot' -SourceRoots @('u5/app','u5/bsp','u5/rtos','u5/ui','contracts') -CompileCommands '$escapedCompileCommands'"
& $powershell -NoProfile -ExecutionPolicy Bypass -Command $qualityCommand 2>&1 |
    Tee-Object -FilePath $LogPath -Append
$code = $LASTEXITCODE
"exitCode=$code" | Add-Content -Encoding utf8 -LiteralPath $LogPath
exit $code
}
finally { Exit-WorkspaceLease -Lease $lease }
