[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [switch]$PreflightOnly,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')]
    [string]$RunId = 'u5-cota-probe-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff')
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$venvHil = Join-Path (Split-Path (Split-Path $root -Parent) -Parent) '.venv\Scripts\agentic-hil.exe'
$agenticHil = if ($env:AGENTIC_HIL_EXE) { $env:AGENTIC_HIL_EXE } elseif (Test-Path -LiteralPath $venvHil -PathType Leaf) { $venvHil } else { (Get-Command agentic-hil -ErrorAction Stop).Source }
$config = Join-Path $env:APPDATA 'agentic-hil\projects\companion-core-u5-root\config.yaml'
$expectedConfigSha256 = '73642fe2a7d0e20c63ff7b8260c42642af53035bc9080436e06929431d771029'
$policy = Join-Path $root '.agentic-hil\openocd-diagnostic-policy.yaml'
$evidenceRoot = Join-Path $root 'artifacts\u5\cota-probe-identity-20260927'
$evidencePath = Join-Path $evidenceRoot "$RunId.json"

if (-not (Test-Path -LiteralPath $agenticHil -PathType Leaf) -or
    -not (Test-Path -LiteralPath $config -PathType Leaf) -or
    -not (Test-Path -LiteralPath $policy -PathType Leaf)) {
    throw 'The configured U5 Agentic HIL executable, configuration or read-only policy is missing.'
}
$configSha256 = (Get-FileHash -LiteralPath $config -Algorithm SHA256).Hash.ToLowerInvariant()
if ($configSha256 -ne $expectedConfigSha256) {
    throw 'U5 Agentic HIL configuration changed since the approved quarantine recovery.'
}
$policyText = Get-Content -LiteralPath $policy -Raw
foreach ($line in @('authority: agentic-hil', 'backend: openocd', 'target: u5-board',
                    'mcu: STM32U575', 'read_only: true', '- probe_target',
                    'allow_raw_debugger_commands: false', 'allow_mass_erase: false',
                    'deny_unknown_actions: true', 'require_safe_cleanup: true')) {
    if ($policyText -notmatch ('(?m)^\s*' + [regex]::Escape($line) + '\s*$')) {
        throw "U5 read-only policy is missing $line"
    }
}

$previousConfig = [Environment]::GetEnvironmentVariable('AGENTIC_HIL_CONFIG', 'Process')
[Environment]::SetEnvironmentVariable('AGENTIC_HIL_CONFIG', $config, 'Process')
try {
    function Get-LeaseStatus {
        $json = & $agenticHil lease-status
        if ($LASTEXITCODE -ne 0) { throw 'Agentic HIL lease-status failed.' }
        $status = ($json -join "`n") | ConvertFrom-Json
        if ($status.ok -ne $true) { throw 'Agentic HIL lease-status did not succeed.' }
        return $status
    }

    $before = Get-LeaseStatus
    if ($before.blocked -or $before.owner_active -or $null -ne $before.quarantine_id) {
        throw 'U5 probe is owned or quarantined; no target action is allowed.'
    }
    if ($PreflightOnly) {
        [ordered]@{ status = 'preflight-pass'; target = 'u5-board'; configSha256 = $configSha256;
                    blocked = $before.blocked; hardwareAction = 'not-run' } | ConvertTo-Json -Compress
        return
    }
    if (-not $AllowHardware) { throw 'Read-only U5 target detection requires -AllowHardware.' }

    Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
    $lease = Enter-WorkspaceLease -Lane u5 -Resource probe-identity -TaskId u5-cota-probe-identity-20260927 -RunId $RunId -LockRoot (Join-Path $root 'artifacts\u5\locks') -FailFast
    try {
        $result = $null
        $failure = $null
        $process = $null
        try {
            $start = [Diagnostics.ProcessStartInfo]::new()
            $start.FileName = $agenticHil
            $start.Arguments = 'mcp-stdio'
            $start.WorkingDirectory = $root
            $start.UseShellExecute = $false
            $start.CreateNoWindow = $true
            $start.RedirectStandardInput = $true
            $start.RedirectStandardOutput = $true
            $process = [Diagnostics.Process]::new()
            $process.StartInfo = $start
            if (-not $process.Start()) { throw 'Agentic HIL MCP failed to start.' }

            function Invoke-Mcp([int]$id, [string]$method, [object]$parameters) {
                $request = @{ jsonrpc = '2.0'; id = $id; method = $method; params = $parameters } |
                    ConvertTo-Json -Compress -Depth 8
                $process.StandardInput.WriteLine($request)
                $process.StandardInput.Flush()
                $frame = [Text.StringBuilder]::new()
                for ($lineCount = 0; $lineCount -lt 4096; $lineCount++) {
                    $read = $process.StandardOutput.ReadLineAsync()
                    if (-not $read.Wait(45000)) { throw "Agentic HIL MCP timed out on $method." }
                    $line = $read.Result
                    if ($null -eq $line) { throw "Agentic HIL MCP exited during $method." }
                    [void]$frame.AppendLine($line)
                    if ($frame.Length -gt 1048576) { throw 'Agentic HIL MCP response was too large.' }
                    try { $response = $frame.ToString() | ConvertFrom-Json } catch { continue }
                    $frame.Clear() | Out-Null
                    if ($response.id -eq $id) { return $response }
                }
                throw "Agentic HIL MCP response line limit exceeded on $method."
            }

            [void](Invoke-Mcp 1 'initialize' @{
                protocolVersion = '2025-06-18'
                clientInfo = @{ name = 'companion-core-u5-probe'; version = '1' }
                capabilities = @{}
            })
            $process.StandardInput.WriteLine((@{ jsonrpc = '2.0'; method = 'notifications/initialized'; params = @{} } | ConvertTo-Json -Compress))
            $process.StandardInput.Flush()
            $response = Invoke-Mcp 2 'tools/call' @{ name = 'probe_target'; arguments = @{} }
            if ($null -ne $response.error -or $null -eq $response.result.structuredContent) {
                throw 'Agentic HIL probe_target returned no structured result.'
            }
            $result = $response.result.structuredContent
        }
        catch { $failure = $_.Exception.Message }
        finally {
            if ($null -ne $process) {
                if (-not $process.HasExited) {
                    $process.StandardInput.Close()
                    if (-not $process.WaitForExit(5000)) { $process.Kill() }
                }
                $process.Dispose()
            }
        }
        $after = Get-LeaseStatus
        $passed = $null -eq $failure -and $null -ne $result -and $result.ok -eq $true -and
                  $result.target_detected -eq $true -and $result.success_confirmed -eq $true -and
                  $result.safe_state_confirmed -eq $true -and $result.audit_ok -eq $true -and
                  $result.lease_state -eq 'released' -and $result.quarantined -eq $false -and
                  $after.blocked -eq $false -and $after.owner_active -eq $false -and
                  $null -eq $after.quarantine_id
        New-Item -ItemType Directory -Force -Path $evidenceRoot | Out-Null
        [ordered]@{
            schemaVersion = 1
            kind = 'u5-cota-read-only-probe-identity'
            runId = $RunId
            status = if ($passed) { 'passed' } else { 'failed' }
            target = @{ boardId = 'u5-board'; mcu = 'STM32U575' }
            configSha256 = $configSha256
            action = 'probe_target'
            flash = 'not-run'
            reset = 'not-run'
            debugSession = 'not-run'
            beforeLease = $before
            result = $result
            afterLease = $after
            failure = $failure
        } | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $evidencePath -Encoding utf8
        if (-not $passed) { throw "U5 read-only probe failed; inspect $evidencePath" }
        Write-Output "PASS: U5 target detected and lease released; evidence $evidencePath"
    }
    finally { Exit-WorkspaceLease -Lease $lease }
}
finally { [Environment]::SetEnvironmentVariable('AGENTIC_HIL_CONFIG', $previousConfig, 'Process') }
