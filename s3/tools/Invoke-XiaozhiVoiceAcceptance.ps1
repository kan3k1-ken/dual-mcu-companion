[CmdletBinding()]
param(
    [ValidateRange(20, 90)][int]$CaptureSeconds = 55,
    [string]$CapturePath,
    [string]$QueryText = '查询设备状态。',
    [string]$QueryVoice = 'Microsoft Huihui Desktop'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$venvHil = Join-Path (Split-Path (Split-Path $root -Parent) -Parent) '.venv\Scripts\agentic-hil.exe'
$hilExecutable = if ($env:AGENTIC_HIL_EXE) { $env:AGENTIC_HIL_EXE } elseif (Test-Path -LiteralPath $venvHil -PathType Leaf) { $venvHil } else { (Get-Command agentic-hil -ErrorAction Stop).Source }
$hilConfig = if ($env:AGENTIC_HIL_CONFIG) { $env:AGENTIC_HIL_CONFIG } else { Join-Path $env:APPDATA 'agentic-hil\projects\companion-core-s3-esp32s3\config.yaml' }
$fixture = Join-Path $root 'artifacts\s3\hil\s3-espclaw-status-acoustic-diagnostic2-20260904-fixture.wav'

if ([string]::IsNullOrWhiteSpace($CapturePath)) {
    $CapturePath = Join-Path $root ('artifacts\s3\hil\s3-xiaozhi-main-loop-tick-voice-' +
        [DateTime]::UtcNow.ToString('yyyyMMddHHmmss') + '.log')
}
$CapturePath = [IO.Path]::GetFullPath($CapturePath)

function Invoke-Mcp {
    param([Diagnostics.Process]$Process, [int]$Id, [string]$Method, [hashtable]$Params)

    $Process.StandardInput.WriteLine((@{ jsonrpc = '2.0'; id = $Id; method = $Method; params = $Params } |
        ConvertTo-Json -Compress -Depth 8))
    $Process.StandardInput.Flush()
    while ($true) {
        $line = $Process.StandardOutput.ReadLine()
        if ($null -eq $line) { throw "Agentic-HIL ended while waiting for $Method." }
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        $reply = $line | ConvertFrom-Json
        if ($null -ne $reply.PSObject.Properties['id'] -and [int]$reply.id -eq $Id) { return $reply }
    }
}

function Invoke-HilTool {
    param([Diagnostics.Process]$Process, [int]$Id, [string]$Name, [hashtable]$Arguments)

    $reply = Invoke-Mcp $Process $Id 'tools/call' @{ name = $Name; arguments = $Arguments }
    if ($null -ne $reply.PSObject.Properties['error']) { throw "Agentic-HIL protocol error from $Name." }
    $result = $reply.result.structuredContent
    if (-not [bool]$result.ok) { throw "Agentic-HIL $Name failed: $($result.summary)" }
    return $result
}

foreach ($path in @($fixture, $hilExecutable, $hilConfig)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required voice acceptance input was not found: $path" }
}

$fixtureHash = (Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
if ($fixtureHash -ne '63F1F039FC80E6DC276A3A822AEE1BF332CFD67496D9986E8C79495A9594866B') {
    throw 'The voice fixture is not the approved 你好小智，查询设备状态。 recording.'
}

$info = [Diagnostics.ProcessStartInfo]::new()
$info.FileName = $hilExecutable
$info.Arguments = 'mcp-stdio'
$info.WorkingDirectory = $root
$info.Environment['AGENTIC_HIL_CONFIG'] = $hilConfig
$info.UseShellExecute = $false
$info.RedirectStandardInput = $true
$info.RedirectStandardOutput = $true
$info.RedirectStandardError = $true
$info.CreateNoWindow = $true

$hil = [Diagnostics.Process]::new()
$hil.StartInfo = $info
$capture = [Text.StringBuilder]::new()
$sessionStarted = $false
$sessionStopped = $false
$queryPlayed = $false
$serverTtsObserved = $false
$requestId = 10
try {
    if (-not $hil.Start()) { throw 'Agentic-HIL did not start.' }
    $stderrDrain = $hil.StandardError.ReadToEndAsync()
    [void](Invoke-Mcp $hil 1 'initialize' @{ protocolVersion = '2025-06-18'; clientInfo = @{ name = 's3-xiaozhi-voice-acceptance'; version = '1' }; capabilities = @{} })
    $hil.StandardInput.WriteLine('{"jsonrpc":"2.0","method":"notifications/initialized","params":{}}')
    $hil.StandardInput.Flush()
    [void](Invoke-HilTool $hil $requestId 'com_session_start' @{ port_id = 'esp32s3-com23-uart'; clear_buffer = $true })
    $requestId++
    $sessionStarted = $true
    [Threading.Tasks.Task]::Delay(1200).GetAwaiter().GetResult()
    # The server commonly acknowledges the wake before it opens the first
    # conversational listening turn. Play the request only after that TTS
    # turn ends, otherwise the wake acknowledgment overlaps the query.
    ([System.Media.SoundPlayer]::new($fixture)).Play()
    $deadline = [DateTime]::UtcNow.AddSeconds($CaptureSeconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        $read = Invoke-HilTool $hil $requestId 'com_read' @{ port_id = 'esp32s3-com23-uart'; max_bytes = 8192; wait_timeout_s = 0.25 }
        $requestId++
        $chunk = [string]$read.data.text
        [void]$capture.Append($chunk)
        if ($chunk.Contains('WebSocket binary TTS audio queued')) { $serverTtsObserved = $true }
        if (-not $queryPlayed -and $serverTtsObserved -and
            $chunk.Contains('Xiaozhi post-start audio handoff active=1')) {
            Add-Type -AssemblyName System.Speech
            $speaker = [System.Speech.Synthesis.SpeechSynthesizer]::new()
            try {
                $speaker.SelectVoice($QueryVoice)
                $speaker.Speak($QueryText)
            }
            finally { $speaker.Dispose() }
            $queryPlayed = $true
            $queryHash = [Convert]::ToHexString(
                [Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($QueryText)))
            [void]$capture.AppendLine('QUERY_PLAYED=1')
            [void]$capture.AppendLine("QUERY_TEXT_SHA256=$queryHash")
        }
    }
}
finally {
    if ($sessionStarted -and -not $hil.HasExited) {
        try {
            $stopped = Invoke-HilTool $hil $requestId 'com_session_stop' @{ port_id = 'esp32s3-com23-uart' }
            $sessionStopped = ([bool]$stopped.safe_state_confirmed -and $stopped.lease_state -eq 'released')
            [void]$capture.AppendLine("`nLEASE_STATE=$($stopped.lease_state)")
            [void]$capture.AppendLine("SAFE_STATE_CONFIRMED=$($stopped.safe_state_confirmed)")
        }
        catch { [void]$capture.AppendLine("COM_SESSION_STOP_ERROR=$($_.Exception.Message)") }
    }
    [IO.Directory]::CreateDirectory((Split-Path -Parent $CapturePath)) | Out-Null
    [IO.File]::WriteAllText($CapturePath, $capture.ToString(), [Text.UTF8Encoding]::new($false))
    if (-not $hil.HasExited) { $hil.StandardInput.Close(); [void]$hil.WaitForExit(5000) }
    $hil.Dispose()
}

$text = [IO.File]::ReadAllText($CapturePath)
$required = @('wake event detected', 'Xiaozhi listen/start accepted', 'WebSocket Opus uplink sent')
$forbidden = @('task_wdt:', 'Guru Meditation', 'rst:', 'panic', 'i2c_probe', 'lua_run_script', 'reason=5')
Write-Output 'VOICE_REPLAY=你好小智，查询设备状态。'
Write-Output "FIXTURE_SHA256=$fixtureHash"
foreach ($marker in $required + $forbidden + @('companion_core', 'status.get', 'snapshot=read-only local status', 'MCP tool result sent')) {
    Write-Output "MARKER $marker=$(([regex]::Matches($text, [regex]::Escape($marker))).Count)"
}
Write-Output "CAPTURE_PATH=$CapturePath"
Write-Output "CAPTURE_BYTES=$([IO.File]::ReadAllBytes($CapturePath).Length)"
Write-Output "QUERY_PLAYED=$queryPlayed"
Write-Output "SERVER_TTS_OBSERVED=$serverTtsObserved"
if (-not $sessionStopped) { throw 'COM23 was not safely released.' }
if (-not $serverTtsObserved) { throw 'The wake acknowledgement TTS was not observed.' }
if (-not $queryPlayed) { throw 'The server never reopened the listening turn for the standalone status query.' }
foreach ($marker in $required) { if (-not $text.Contains($marker)) { throw "Voice acceptance missing required marker: $marker" } }
foreach ($marker in $forbidden) { if ($text.Contains($marker)) { throw "Voice acceptance observed forbidden marker: $marker" } }
if (-not ($text.Contains('snapshot=read-only local status') -or $text.Contains('MCP tool result sent'))) {
    throw 'Voice acceptance did not reach the bounded local status result.'
}
