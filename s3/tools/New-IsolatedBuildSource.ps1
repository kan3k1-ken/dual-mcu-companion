[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [Parameter(Mandatory = $true)][string]$Destination
)

$ErrorActionPreference = 'Stop'
$projectPath = [IO.Path]::GetFullPath($ProjectRoot)
$destinationPath = [IO.Path]::GetFullPath($Destination)
$projectItem = Get-Item -LiteralPath $projectPath -Force
if (($projectItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
    throw "Refusing an S3 project root that is a reparse point: $projectPath"
}
$pioDirectory = Join-Path $projectPath '.pio'
if (-not (Test-Path -LiteralPath $pioDirectory -PathType Container)) {
    New-Item -ItemType Directory -Path $pioDirectory | Out-Null
}
$pioItem = Get-Item -LiteralPath $pioDirectory -Force
if (($pioItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
    throw "Refusing an S3 .pio directory that is a reparse point: $pioDirectory"
}
$pioRoot = [IO.Path]::GetFullPath($pioDirectory).TrimEnd('\') + '\'
if (-not [string]::Equals([IO.Path]::GetFullPath((Split-Path -Parent $destinationPath)), [IO.Path]::GetFullPath($pioDirectory), [StringComparison]::OrdinalIgnoreCase) -or
    (Split-Path -Leaf $destinationPath) -notmatch '^cota-release-source-[A-Za-z0-9._-]+$') {
    throw "Refusing an isolated S3 build source outside its direct unique .pio child path: $destinationPath"
}
if (Test-Path -LiteralPath $destinationPath) {
    throw "Refusing to replace an existing isolated S3 build source: $destinationPath"
}

$git = (Get-Command git -ErrorAction Stop).Source
$repositoryRoot = (& $git -C $projectPath rev-parse --show-toplevel 2>&1 | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or
    -not [string]::Equals([IO.Path]::GetFullPath($repositoryRoot), $projectPath, [StringComparison]::OrdinalIgnoreCase)) {
    throw "S3 project root is not the root of its independent Git repository: $projectPath"
}

$status = @(& $git -C $projectPath status --porcelain=v1 --untracked-files=all 2>&1)
if ($LASTEXITCODE -ne 0) { throw "Could not inspect S3 source status: $($status -join ' ')" }
if ($status.Count -gt 0) { throw "Release source snapshot requires a clean S3 worktree: $($status -join '; ')" }

$commit = (& $git -C $projectPath rev-parse HEAD 2>&1 | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $commit -notmatch '^[0-9a-f]{40}$') {
    throw "Could not resolve an exact S3 source commit: $commit"
}

$archivePath = $destinationPath + '.zip'
$destinationCreated = $false
try {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destinationPath) | Out-Null
    & $git -C $projectPath archive --format=zip "--output=$archivePath" $commit
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $archivePath -PathType Leaf)) {
        throw "Could not archive clean S3 commit $commit."
    }
    $archiveHash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash.ToLowerInvariant()
    $destinationCreated = $true
    $nativeArchiveTool = Get-Command tar.exe -ErrorAction SilentlyContinue
    if ($null -ne $nativeArchiveTool) {
        New-Item -ItemType Directory -Path $destinationPath | Out-Null
        & $nativeArchiveTool.Source -xf $archivePath -C $destinationPath
        if ($LASTEXITCODE -ne 0) { throw 'Native extraction of the clean S3 archive failed.' }
    }
    else { Expand-Archive -LiteralPath $archivePath -DestinationPath $destinationPath }

    # dependencies.lock records absolute paths for local components. A clean
    # archive is rebuilt under a different ignored directory, so relocate only
    # those snapshot-local paths before ESP-IDF compares the lock with the
    # manifests. The committed source tree is never changed.
    $snapshotLockPath = Join-Path $destinationPath 'dependencies.lock'
    $snapshotLockText = [IO.File]::ReadAllText($snapshotLockPath)
    $sourceRootForYaml = $projectPath.TrimEnd('\')
    $snapshotRootForYaml = $destinationPath.TrimEnd('\')
    $relocatedLockText = $snapshotLockText.Replace($sourceRootForYaml, $snapshotRootForYaml)
    if ([string]::Equals($relocatedLockText, $snapshotLockText, [StringComparison]::Ordinal)) {
        throw 'The isolated dependencies.lock contained no local source paths to relocate.'
    }
    [IO.File]::WriteAllText($snapshotLockPath, $relocatedLockText, [Text.UTF8Encoding]::new($false))
    if ($relocatedLockText.Contains($sourceRootForYaml + '\components')) {
        throw 'The isolated dependencies.lock still contains the original S3 source root.'
    }

    # Freeze only the shared compilation inputs, not either board tree. Their
    # hashes supplement the board-local commit because they live outside S3.
    $workspacePath = Split-Path -Parent $projectPath
    $sharedRoot = Join-Path $destinationPath '.companion-shared'
    if (Test-Path -LiteralPath $sharedRoot) {
        throw 'The archived S3 source must not contain staged shared inputs.'
    }
    $sharedInputs = @()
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
            $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
            $stagedFile = Join-Path $stagedDirectory $file.Name
            Copy-Item -LiteralPath $file.FullName -Destination $stagedFile
            if ((Get-FileHash -LiteralPath $stagedFile -Algorithm SHA256).Hash.ToLowerInvariant() -ne $hash) {
                throw "Shared input changed while staging: $($file.FullName)"
            }
            $sharedInputs += [pscustomobject]@{
                RelativePath = (Join-Path $relativeDirectory $file.Name).Replace('\', '/')
                Source = $file.FullName
                StagedPath = $stagedFile
                Sha256 = $hash
            }
        }
    }

    foreach ($requiredPath in @('platformio.ini', 'CMakeLists.txt', 'dependencies.lock', 'managed_components')) {
        if (-not (Test-Path -LiteralPath (Join-Path $destinationPath $requiredPath))) {
            throw "Isolated S3 source snapshot is incomplete; missing $requiredPath."
        }
    }
    $snapshotCommit = (& $git -C $destinationPath rev-parse HEAD 2>&1 | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or $snapshotCommit -ne $commit) {
        throw "Isolated S3 source does not resolve to its recorded commit: expected=$commit actual=$snapshotCommit"
    }

    [pscustomobject]@{
        ProjectRoot = $destinationPath
        Commit = $commit
        ArchiveSha256 = $archiveHash
        SharedRoot = $sharedRoot
        SharedInputs = $sharedInputs
    }
}
catch {
    if ($destinationCreated -and (Test-Path -LiteralPath $destinationPath -PathType Container)) {
        $resolvedDestination = [IO.Path]::GetFullPath($destinationPath)
        if ($resolvedDestination.StartsWith($pioRoot, [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $resolvedDestination -Recurse -Force
        }
    }
    throw
}
finally {
    if (Test-Path -LiteralPath $archivePath -PathType Leaf) {
        $resolvedArchive = [IO.Path]::GetFullPath($archivePath)
        if ($resolvedArchive.StartsWith($pioRoot, [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $resolvedArchive -Force
        }
    }
}
