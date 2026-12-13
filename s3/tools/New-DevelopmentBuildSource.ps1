[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [Parameter(Mandatory = $true)][string]$Destination,
    [Parameter(Mandatory = $true)][string]$LogPath
)

$ErrorActionPreference = 'Stop'
$projectPath = [IO.Path]::GetFullPath($ProjectRoot)
$destinationPath = [IO.Path]::GetFullPath($Destination)
$projectItem = Get-Item -LiteralPath $projectPath -Force
if (-not $projectItem.PSIsContainer -or
    ($projectItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
    throw "Refusing an invalid S3 development source root: $projectPath"
}

$pioDirectory = Join-Path $projectPath '.pio'
$pioItem = Get-Item -LiteralPath $pioDirectory -Force -ErrorAction Stop
if (-not $pioItem.PSIsContainer -or
    ($pioItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
    throw "Refusing an invalid S3 build output directory: $pioDirectory"
}
$expectedParent = [IO.Path]::GetFullPath($pioDirectory)
if (-not [string]::Equals(
        [IO.Path]::GetFullPath((Split-Path -Parent $destinationPath)),
        $expectedParent,
        [StringComparison]::OrdinalIgnoreCase) -or
    (Split-Path -Leaf $destinationPath) -notmatch '^development-build-source-[A-Za-z0-9._-]+$') {
    throw "Refusing a development build source outside its unique S3 .pio child: $destinationPath"
}
if (Test-Path -LiteralPath $destinationPath) {
    throw "Refusing to replace an existing S3 development source: $destinationPath"
}

$robocopy = Join-Path $env:SystemRoot 'System32\robocopy.exe'
if (-not (Test-Path -LiteralPath $robocopy -PathType Leaf)) {
    throw "Windows Robocopy was not found: $robocopy"
}
New-Item -ItemType Directory -Path $destinationPath | Out-Null
$excludedDirectories = @(
    (Join-Path $projectPath '.git'),
    (Join-Path $projectPath '.pio'),
    (Join-Path $projectPath 'artifacts')
)
$copyArguments = @(
    '/E', '/XJ', '/R:1', '/W:1', '/NFL', '/NDL', '/NJH', '/NJS', '/NP', '/XD'
) + $excludedDirectories
$copyOutput = @(& $robocopy $projectPath $destinationPath @copyArguments 2>&1)
$copyExit = $LASTEXITCODE
[IO.File]::AppendAllText(
    $LogPath,
    (($copyOutput | ForEach-Object { [string]$_ }) -join "`n") + "`n",
    [Text.UTF8Encoding]::new($false)
)
if ($copyExit -ge 8) {
    throw "Robocopy failed while staging the S3 development source (exit $copyExit)."
}

foreach ($requiredFile in @(
    'platformio.ini',
    'dependencies.lock',
    'sdkconfig.telesky-esp32-s3',
    'managed_components\espressif__esp_board_manager\gen_codes\Kconfig.in'
)) {
    if (-not (Test-Path -LiteralPath (Join-Path $destinationPath $requiredFile) -PathType Leaf)) {
        throw "The S3 development source is missing required input: $requiredFile"
    }
}

$snapshotLockPath = Join-Path $destinationPath 'dependencies.lock'
$snapshotLockText = [IO.File]::ReadAllText($snapshotLockPath)
$sourceRootForYaml = $projectPath.TrimEnd('\')
$snapshotRootForYaml = $destinationPath.TrimEnd('\')
$relocatedLockText = $snapshotLockText.Replace($sourceRootForYaml, $snapshotRootForYaml)
if ([string]::Equals($relocatedLockText, $snapshotLockText, [StringComparison]::Ordinal)) {
    throw 'The staged dependencies.lock contained no S3-local paths to relocate.'
}
[IO.File]::WriteAllText($snapshotLockPath, $relocatedLockText, [Text.UTF8Encoding]::new($false))
if ($relocatedLockText.Contains($sourceRootForYaml + '\components')) {
    throw 'The staged dependencies.lock still contains the original S3 source root.'
}

$workspacePath = Split-Path -Parent $projectPath
$sharedRoot = Join-Path $destinationPath '.companion-shared'
foreach ($relativeDirectory in @('contracts', 'third_party\slvdev_esp32_ai\runtime')) {
    $sourceDirectory = Join-Path $workspacePath $relativeDirectory
    $sourceItem = Get-Item -LiteralPath $sourceDirectory -Force
    if (-not $sourceItem.PSIsContainer -or
        ($sourceItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing an invalid shared build input directory: $sourceDirectory"
    }
    $sharedFiles = @(Get-ChildItem -LiteralPath $sourceDirectory -File |
        Where-Object { $_.Extension -in @('.c', '.h') } | Sort-Object Name)
    if ($sharedFiles.Count -eq 0) {
        throw "Shared build input directory contains no C/header inputs: $sourceDirectory"
    }
    $stagedDirectory = Join-Path $sharedRoot $relativeDirectory
    New-Item -ItemType Directory -Path $stagedDirectory -Force | Out-Null
    foreach ($file in $sharedFiles) {
        if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            throw "Refusing a reparse-point shared build input: $($file.FullName)"
        }
        Copy-Item -LiteralPath $file.FullName -Destination (Join-Path $stagedDirectory $file.Name)
    }
}

[pscustomobject]@{
    ProjectRoot = $destinationPath
    SharedRoot = $sharedRoot
    CopyExitCode = $copyExit
}
