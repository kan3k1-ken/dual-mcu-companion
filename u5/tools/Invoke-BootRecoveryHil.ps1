[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [Parameter(Mandatory = $true)][ValidatePattern('^COM[0-9]+$')][string]$Port,
    [Parameter(Mandatory = $true)][string]$ImageManifestPath,
    [switch]$SoftwareEntry,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')]
    [string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID
)

$ErrorActionPreference = 'Stop'
$secondaryAddress = '0x080F0000'
$slotBytes = 832KB
$recoveryBaud = 115200
$chunkBytes = 512
$maximumRetries = 3
$ackTimeoutMilliseconds = 1500
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $root 'u5'
$hardwareRoot = [IO.Path]::GetFullPath((Join-Path $root 'artifacts\u5\hardware')).TrimEnd('\')

function ComputeCrc32 {
    param([Parameter(Mandatory = $true)][byte[]]$Bytes)

    [uint64]$crc = 4294967295
    foreach ($byte in $Bytes) {
        $crc = ($crc -bxor [uint64]$byte) -band 4294967295
        for ($bit = 0; $bit -lt 8; ++$bit) {
            $crc = if (($crc -band 1) -ne 0) {
                (($crc -shr 1) -bxor [uint64]3988292384) -band 4294967295
            } else {
                ($crc -shr 1) -band 4294967295
            }
        }
    }
    return [uint32](($crc -bxor [uint64]4294967295) -band 4294967295)
}

function New-RecoveryDataFrame {
    param(
        [Parameter(Mandatory = $true)][uint32]$Sequence,
        [Parameter(Mandatory = $true)][uint32]$Offset,
        [Parameter(Mandatory = $true)][byte[]]$Payload
    )

    if ($Payload.Length -ne $chunkBytes) { throw "Recovery payload must be exactly $chunkBytes bytes." }
    [byte[]]$frame = [byte[]]::new(16 + $Payload.Length)
    $frame[0] = 0xa5
    $frame[1] = 1
    [Array]::Copy([BitConverter]::GetBytes($Sequence), 0, $frame, 2, 4)
    [Array]::Copy([BitConverter]::GetBytes($Offset), 0, $frame, 6, 4)
    [Array]::Copy([BitConverter]::GetBytes([uint16]$Payload.Length), 0, $frame, 10, 2)
    [Array]::Copy($Payload, 0, $frame, 12, $Payload.Length)
    [byte[]]$crcInput = [byte[]]::new(11 + $Payload.Length)
    [Array]::Copy($frame, 1, $crcInput, 0, $crcInput.Length)
    [Array]::Copy([BitConverter]::GetBytes((ComputeCrc32 -Bytes $crcInput)), 0, $frame,
        12 + $Payload.Length, 4)
    return $frame
}

function Read-RecoveryControlFrame {
    param([Parameter(Mandatory = $true)][System.IO.Ports.SerialPort]$SerialPort)

    [byte[]]$control = [byte[]]::new(10)
    $control[0] = [byte]$SerialPort.ReadByte()
    if ($control[0] -ne 0xa5) {
        throw ('Unexpected recovery serial byte 0x{0:X2}; expected a protocol control frame.' -f $control[0])
    }
    for ($index = 1; $index -lt $control.Length; ++$index) {
        $control[$index] = [byte]$SerialPort.ReadByte()
    }
    if ($control[1] -ne 2 -and $control[1] -ne 3) {
        throw "Unexpected recovery control type $($control[1])."
    }
    [byte[]]$crcInput = [byte[]]::new(5)
    [Array]::Copy($control, 1, $crcInput, 0, $crcInput.Length)
    if ([BitConverter]::ToUInt32($control, 6) -ne (ComputeCrc32 -Bytes $crcInput)) {
        throw 'Recovery control-frame CRC32 is invalid.'
    }
    return [pscustomobject]@{
        Type = $control[1]
        Sequence = [BitConverter]::ToUInt32($control, 2)
    }
}

if ([string]::IsNullOrWhiteSpace($RunId)) {
    $RunId = 'u5-ota-recovery-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff')
}

$status = @(git -C $u5Root status --porcelain)
if ($LASTEXITCODE -ne 0 -or $status.Count -ne 0) {
    throw 'Refusing Bootloader recovery transfer from a dirty U5 board-local worktree.'
}
$currentCommit = (git -C $u5Root rev-parse HEAD).Trim().ToLowerInvariant()
$manifestPath = [IO.Path]::GetFullPath($ImageManifestPath)
if (-not $manifestPath.StartsWith($hardwareRoot + '\', [StringComparison]::OrdinalIgnoreCase) -or
    -not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
    throw 'The Bootloader recovery manifest must be an existing file under artifacts/u5/hardware.'
}
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.kind -ne 'u5-ota-hil-image-v1' -or $manifest.commit -ne $currentCommit -or
    $null -eq $manifest.signedUpgrade -or $manifest.signedUpgrade.slotAddress -ne $secondaryAddress -or
    [uint64]$manifest.signedUpgrade.bytes -ne [uint64]$slotBytes -or
    $manifest.signedUpgrade.sha256 -notmatch '^[a-fA-F0-9]{64}$') {
    throw 'Recovery transfer requires the current clean commit and its exact Secondary-slot manifest.'
}
$upgradePath = [IO.Path]::GetFullPath((Join-Path $root $manifest.signedUpgrade.path))
if (-not $upgradePath.StartsWith($hardwareRoot + '\', [StringComparison]::OrdinalIgnoreCase) -or
    -not (Test-Path -LiteralPath $upgradePath -PathType Leaf) -or
    (Get-Item -LiteralPath $upgradePath).Length -ne $slotBytes -or
    -not [string]::Equals((Get-FileHash -LiteralPath $upgradePath -Algorithm SHA256).Hash,
        $manifest.signedUpgrade.sha256, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Recovery image path, size or SHA-256 does not match its manifest.'
}

Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$taskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) {
    'u5-ota-mcuboot-chain-v1-20260905'
} else {
    $env:EMBEDDED_TASK_ID
}
$lease = Enter-WorkspaceLease -Lane u5 -Resource hil -TaskId $taskId -RunId $RunId `
    -LockRoot (Join-Path $root 'artifacts\u5\locks') -FailFast
$serial = $null
try {
    [byte[]]$image = [IO.File]::ReadAllBytes($upgradePath)
    if ($image.Length -ne $slotBytes -or ($image.Length % $chunkBytes) -ne 0) {
        throw 'Recovery image is not an exact fixed-frame Secondary image.'
    }
    $serial = [System.IO.Ports.SerialPort]::new($Port, $recoveryBaud,
        [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
    $serial.Handshake = [System.IO.Ports.Handshake]::None
    $serial.DtrEnable = $false
    $serial.RtsEnable = $false
    $serial.ReadTimeout = $ackTimeoutMilliseconds
    $serial.WriteTimeout = $ackTimeoutMilliseconds
    $serial.Open()

    if ($SoftwareEntry) {
        # The separately scoped reset owner resets after this sender opens.
        # This probe does not carry image bytes and never authorizes erasure.
        [uint32]$entryValue = 0x31524342
        [byte[]]$entryFrame = [byte[]]::new(10)
        $entryFrame[0] = 0xa5
        $entryFrame[1] = 3
        [Array]::Copy([BitConverter]::GetBytes($entryValue), 0, $entryFrame, 2, 4)
        [byte[]]$entryCrc = [byte[]]::new(5)
        [Array]::Copy($entryFrame, 1, $entryCrc, 0, 5)
        [Array]::Copy([BitConverter]::GetBytes((ComputeCrc32 -Bytes $entryCrc)), 0, $entryFrame, 6, 4)
        $entryDeadline = [DateTime]::UtcNow.AddSeconds(10)
        $entered = $false
        $serial.ReadTimeout = 50
        while ([DateTime]::UtcNow -lt $entryDeadline -and -not $entered) {
            $serial.Write($entryFrame, 0, $entryFrame.Length)
            try {
                $control = Read-RecoveryControlFrame -SerialPort $serial
                $entered = $control.Type -eq 2 -and $control.Sequence -eq $entryValue
            } catch [TimeoutException] {
                # Normal runtime/empty UART before the explicit reset.
            } catch {
                # Existing JSON telemetry is not a recovery acknowledgement.
            }
        }
        $serial.ReadTimeout = $ackTimeoutMilliseconds
        if (-not $entered) { throw 'Software recovery entry not acknowledged; no image data sent.' }
    }

    $startedAt = [DateTime]::UtcNow
    [uint32]$expectedSequence = 0
    [uint32]$offset = 0
    while ($offset -lt $image.Length) {
        [byte[]]$payload = [byte[]]::new($chunkBytes)
        [Array]::Copy($image, [int]$offset, $payload, 0, $chunkBytes)
        [byte[]]$frame = New-RecoveryDataFrame -Sequence $expectedSequence -Offset $offset -Payload $payload
        $accepted = $false
        for ($attempt = 0; $attempt -le $maximumRetries -and -not $accepted; ++$attempt) {
            $serial.Write($frame, 0, $frame.Length)
            try {
                $control = Read-RecoveryControlFrame -SerialPort $serial
            }
            catch [TimeoutException] {
                if ($attempt -eq $maximumRetries) { throw "Recovery ACK timeout at frame $expectedSequence." }
                continue
            }
            if ($control.Sequence -ne $expectedSequence) {
                throw "Recovery control sequence $($control.Sequence) does not match expected $expectedSequence."
            }
            if ($control.Type -eq 2) {
                $accepted = $true
                break
            }
            if ($control.Type -ne 3) {
                throw "Unexpected recovery control type $($control.Type)."
            }
            if ($attempt -eq $maximumRetries) { throw "Recovery NACK limit reached at frame $expectedSequence." }
        }
        if (-not $accepted) { throw "Recovery frame $expectedSequence was not acknowledged." }
        ++$expectedSequence
        $offset += $chunkBytes
    }
    if ($expectedSequence -ne [uint32]($slotBytes / $chunkBytes)) {
        throw 'Recovery transfer did not send the expected full Secondary image frame count.'
    }
    $evidence = [ordered]@{
        schemaVersion = 1
        kind = 'u5-ota-recovery-transfer-evidence-v1'
        runId = $RunId
        generatedAt = [DateTime]::UtcNow.ToString('o')
        commit = $currentCommit
        manifest = ('artifacts/u5/hardware/' + [IO.Path]::GetFileName($manifestPath))
        transport = [ordered]@{ port = $Port; baud = $recoveryBaud; dtr = $false; rts = $false; chunkBytes = $chunkBytes; maxRetries = $maximumRetries; softwareEntry = [bool]$SoftwareEntry }
        secondary = [ordered]@{ address = $secondaryAddress; bytes = $slotBytes; sha256 = $manifest.signedUpgrade.sha256; frames = $expectedSequence }
        durationMilliseconds = [int](([DateTime]::UtcNow - $startedAt).TotalMilliseconds)
        verified = $true
    }
    $evidencePath = Join-Path $hardwareRoot "u5-ota-recovery-transfer-$RunId.json"
    $evidence | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $evidencePath -Encoding utf8
    Write-Output "PASS: verified Bootloader recovery transfer evidence written to $evidencePath"
}
catch {
    Write-Error $_
    throw
}
finally {
    if ($null -ne $serial) { $serial.Dispose() }
    Exit-WorkspaceLease -Lease $lease
}
