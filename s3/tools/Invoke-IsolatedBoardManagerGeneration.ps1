[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Python,
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [Parameter(Mandatory = $true)][string]$ComponentRoot,
    [Parameter(Mandatory = $true)][string]$Board,
    [Parameter(Mandatory = $true)][string]$CustomerPath,
    [Parameter(Mandatory = $true)][string]$LogPath
)

$ErrorActionPreference = 'Stop'
$projectPath = [IO.Path]::GetFullPath($ProjectRoot)
$componentPath = [IO.Path]::GetFullPath($ComponentRoot)
$expectedComponent = [IO.Path]::GetFullPath((Join-Path $projectPath 'managed_components\espressif__esp_board_manager'))
if (-not [string]::Equals($componentPath, $expectedComponent, [StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing a Board Manager component outside the S3 project: $componentPath"
}

$generatorPath = Join-Path $componentPath 'gen_bmgr_config_codes.py'
$sourceGenCodes = Join-Path $componentPath 'gen_codes'
$protectedKconfig = Join-Path $componentPath 'gen_codes\Kconfig.in'
foreach ($requiredPath in @($Python, $generatorPath, $protectedKconfig)) {
    if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) {
        throw "Required isolated Board Manager input was not found: $requiredPath"
    }
}
if (-not (Test-Path -LiteralPath $sourceGenCodes -PathType Container)) {
    throw "Required isolated Board Manager output directory was not found: $sourceGenCodes"
}
foreach ($protectedPath in @($componentPath, $sourceGenCodes, $protectedKconfig)) {
    $protectedItem = Get-Item -LiteralPath $protectedPath -Force
    if (($protectedItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing a reparse-point Board Manager input: $protectedPath"
    }
}

$logDirectory = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
$temporaryRoot = Join-Path ([IO.Path]::GetTempPath()) ('s3-board-manager-' + [Guid]::NewGuid().ToString('N'))
$temporaryComponent = Join-Path $temporaryRoot 'espressif__esp_board_manager'
$protectedHashBefore = (Get-FileHash -LiteralPath $protectedKconfig -Algorithm SHA256).Hash
$protectedStream = $null

try {
    New-Item -ItemType Directory -Path $temporaryRoot | Out-Null
    $temporaryItem = Get-Item -LiteralPath $temporaryRoot -Force
    if (($temporaryItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing a reparse-point isolation directory: $temporaryRoot"
    }
    Copy-Item -LiteralPath $componentPath -Destination $temporaryComponent -Recurse -Force
    $isolatedGenerator = Join-Path $temporaryComponent 'gen_bmgr_config_codes.py'
    $isolatedGenCodes = Join-Path $temporaryComponent 'gen_codes'
    $isolatedKconfig = Join-Path $temporaryComponent 'gen_codes\Kconfig.in'
    if (-not (Test-Path -LiteralPath $isolatedGenerator -PathType Leaf)) {
        throw "Isolated Board Manager generator was not copied: $isolatedGenerator"
    }
    $isolatedGenCodesItem = Get-Item -LiteralPath $isolatedGenCodes -Force
    if (($isolatedGenCodesItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing a reparse-point isolated Kconfig output directory: $isolatedGenCodes"
    }

    # The generator writes Kconfig relative to its script directory. Keep the
    # repository copy open read-only as a second guard against path regressions.
    $protectedStream = [IO.File]::Open(
        $protectedKconfig,
        [IO.FileMode]::Open,
        [IO.FileAccess]::Read,
        [IO.FileShare]::Read
    )
    $previousPythonUtf8 = $env:PYTHONUTF8
    try {
        $env:PYTHONUTF8 = '1'
        & $Python $isolatedGenerator -c $CustomerPath -b $Board --project-dir $projectPath 2>&1 |
            Tee-Object -FilePath $LogPath -Append | Out-Host
        $generatorExit = $LASTEXITCODE
    }
    finally {
        $env:PYTHONUTF8 = $previousPythonUtf8
    }

    $protectedHashAfter = (Get-FileHash -LiteralPath $protectedKconfig -Algorithm SHA256).Hash
    if ($protectedHashAfter -ne $protectedHashBefore) {
        throw 'Board Manager generation changed the protected repository Kconfig.in input.'
    }
    if ($generatorExit -ne 0) {
        return [pscustomobject]@{
            ExitCode = $generatorExit
            ProtectedKconfigSha256 = $protectedHashAfter
            TemporaryRoot = $temporaryRoot
        }
    }

    if (-not (Test-Path -LiteralPath $isolatedKconfig -PathType Leaf)) {
        throw "Isolated Board Manager generation did not produce: $isolatedKconfig"
    }
    $projectDefaults = Join-Path $projectPath 'components\gen_bmgr_codes\board_manager.defaults'
    if (-not (Test-Path -LiteralPath $projectDefaults -PathType Leaf)) {
        throw "Board Manager generation did not produce: $projectDefaults"
    }

    $repositoryText = [IO.File]::ReadAllText($protectedKconfig).Replace("`r`n", "`n").Replace("`r", "`n")
    $generatedText = [IO.File]::ReadAllText($isolatedKconfig).Replace("`r`n", "`n").Replace("`r", "`n")
    if (-not [string]::Equals($repositoryText, $generatedText, [StringComparison]::Ordinal)) {
        throw 'Checked-in Board Manager Kconfig.in does not match the isolated generator output.'
    }

    return [pscustomobject]@{
        ExitCode = 0
        ProtectedKconfigSha256 = $protectedHashAfter
        TemporaryRoot = $temporaryRoot
    }
}
finally {
    if ($null -ne $protectedStream) { $protectedStream.Dispose() }
    if (Test-Path -LiteralPath $temporaryRoot -PathType Container) {
        $tempPrefix = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\') + '\'
        $resolvedTemporaryRoot = [IO.Path]::GetFullPath($temporaryRoot)
        if (-not $resolvedTemporaryRoot.StartsWith($tempPrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Refusing to remove temporary path outside the system temp directory: $resolvedTemporaryRoot"
        }
        Remove-Item -LiteralPath $resolvedTemporaryRoot -Recurse -Force
    }
}
