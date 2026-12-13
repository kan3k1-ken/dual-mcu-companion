Set-StrictMode -Version Latest

function Assert-LeaseToken {
    param([Parameter(Mandatory = $true)][string]$Name, [Parameter(Mandatory = $true)][string]$Value)
    if ($Value -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') {
        throw "$Name must match ^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"
    }
}

function Enter-WorkspaceLease {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$Lane,
        [Parameter(Mandatory = $true)][string]$Resource,
        [Parameter(Mandatory = $true)][string]$TaskId,
        [Parameter(Mandatory = $true)][string]$RunId,
        [Parameter(Mandatory = $true)][string]$LockRoot,
        [switch]$FailFast,
        [ValidateRange(1, 300)][int]$WaitSeconds = 30,
        [ValidateRange(1, 86400)][int]$LeaseSeconds = 3600
    )

    foreach ($item in @(
        @{ Name = 'Lane'; Value = $Lane },
        @{ Name = 'Resource'; Value = $Resource },
        @{ Name = 'TaskId'; Value = $TaskId },
        @{ Name = 'RunId'; Value = $RunId }
    )) {
        Assert-LeaseToken -Name $item.Name -Value $item.Value
    }

    $resolvedRoot = [IO.Path]::GetFullPath($LockRoot)
    [IO.Directory]::CreateDirectory($resolvedRoot) | Out-Null
    $path = Join-Path $resolvedRoot "$Lane-$Resource.lock"
    $stream = $null
    $deadline = [DateTimeOffset]::UtcNow.AddSeconds($WaitSeconds)
    while ($null -eq $stream) {
        try {
            $stream = [IO.FileStream]::new(
                $path,
                [IO.FileMode]::OpenOrCreate,
                [IO.FileAccess]::ReadWrite,
                [IO.FileShare]::None
            )
        }
        catch [IO.IOException] {
            if ($FailFast -or [DateTimeOffset]::UtcNow -ge $deadline) {
                throw [InvalidOperationException]::new(
                    "Workspace lease already held: lane=$Lane resource=$Resource path=$path",
                    $_.Exception
                )
            }
            Start-Sleep -Milliseconds 50
        }
    }

    try {
        $now = [DateTimeOffset]::UtcNow
        $record = [ordered]@{
            schemaVersion = 1
            lane = $Lane
            resource = $Resource
            taskId = $TaskId
            runId = $RunId
            pid = $PID
            startedAt = $now.ToString('o')
            expiresAt = $now.AddSeconds($LeaseSeconds).ToString('o')
        }
        $bytes = [Text.UTF8Encoding]::new($false).GetBytes(($record | ConvertTo-Json -Compress))
        $stream.SetLength(0)
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush($true)
        return [pscustomobject]@{
            Lane = $Lane
            Resource = $Resource
            Path = $path
            Stream = $stream
        }
    }
    catch {
        $stream.Dispose()
        throw
    }
}

function Exit-WorkspaceLease {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)]$Lease)
    if ($null -ne $Lease.Stream) {
        $Lease.Stream.Dispose()
    }
}

Export-ModuleMember -Function Enter-WorkspaceLease, Exit-WorkspaceLease
