[CmdletBinding()]
param(
    [ValidatePattern('^https?://[^/]+/?$')]
    [string]$DeviceUrl = 'http://192.168.100.198',
    [ValidateRange(5, 30)]
    [int]$PairingTimeoutSeconds = 12,
    [switch]$PairingProbeOnly,
    [switch]$ProviderStatusOnly,
    [switch]$FaceModelsOnly,
    [switch]$WeChatQrStart,
    [switch]$WeChatQrStatus
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$venvHil = Join-Path (Split-Path (Split-Path $root -Parent) -Parent) '.venv\Scripts\agentic-hil.exe'
$hilExecutable = if ($env:AGENTIC_HIL_EXE) { $env:AGENTIC_HIL_EXE } elseif (Test-Path -LiteralPath $venvHil -PathType Leaf) { $venvHil } else { (Get-Command agentic-hil -ErrorAction Stop).Source }
$hilConfig = if ($env:AGENTIC_HIL_CONFIG) { $env:AGENTIC_HIL_CONFIG } else { Join-Path $env:APPDATA 'agentic-hil\projects\companion-core-s3-esp32s3\config.yaml' }
$baseUri = $DeviceUrl.TrimEnd('/')

$selectedModeCount = [int][bool]$PairingProbeOnly + [int][bool]$ProviderStatusOnly + [int][bool]$FaceModelsOnly +
    [int][bool]$WeChatQrStart + [int][bool]$WeChatQrStatus
if ($selectedModeCount -gt 1) {
    throw 'PairingProbeOnly, ProviderStatusOnly, FaceModelsOnly, WeChatQrStart, and WeChatQrStatus are mutually exclusive.'
}
if (-not (Test-Path -LiteralPath $hilExecutable -PathType Leaf)) {
    throw "Missing configured local S3 serial proxy: $hilExecutable"
}
if (-not (Test-Path -LiteralPath $hilConfig -PathType Leaf)) {
    throw "Missing configured local S3 serial profile: $hilConfig"
}

function Get-ResponseJson {
    param([Parameter(Mandatory = $true)][System.Net.Http.HttpResponseMessage]$Response)

    $body = $Response.Content.ReadAsStringAsync().GetAwaiter().GetResult()
    if (-not $Response.IsSuccessStatusCode) {
        $requestPath = if ($null -eq $Response.RequestMessage -or
                            $null -eq $Response.RequestMessage.RequestUri) {
            'unknown-request'
        }
        else {
            '{0} {1}' -f $Response.RequestMessage.Method.Method,
            $Response.RequestMessage.RequestUri.AbsolutePath
        }
        throw "Device endpoint $requestPath rejected the request with HTTP $([int]$Response.StatusCode)."
    }
    return ($body | ConvertFrom-Json)
}

function Clear-ManagedChars {
    param([AllowNull()][char[]]$Chars)

    if ($null -ne $Chars) { [Array]::Clear($Chars, 0, $Chars.Length) }
}

function Write-LocalQrPng {
    param(
        [Parameter(Mandatory = $true)][string]$Text,
        [Parameter(Mandatory = $true)][string]$OutputPath
    )

    $qrRuntime = Join-Path $env:LOCALAPPDATA 'companion-core\qr-runtime\qrcode-8.2'
    if (-not (Test-Path -LiteralPath (Join-Path $qrRuntime 'qrcode') -PathType Container)) {
        [IO.Directory]::CreateDirectory($qrRuntime) | Out-Null
        $bootstrapInfo = [Diagnostics.ProcessStartInfo]::new()
        $bootstrapInfo.FileName = (Get-Command python -ErrorAction Stop).Source
        foreach ($argument in @('-m', 'pip', 'install', '--disable-pip-version-check', '--no-input',
                                '--target', $qrRuntime, 'qrcode==8.2')) {
            [void]$bootstrapInfo.ArgumentList.Add($argument)
        }
        $bootstrapInfo.UseShellExecute = $false
        $bootstrapInfo.RedirectStandardOutput = $true
        $bootstrapInfo.RedirectStandardError = $true
        $bootstrapInfo.CreateNoWindow = $true
        $bootstrap = [Diagnostics.Process]::new()
        $bootstrap.StartInfo = $bootstrapInfo
        try {
            if (-not $bootstrap.Start()) { throw 'The local QR dependency installer did not start.' }
            $bootstrapOutputDrain = $bootstrap.StandardOutput.ReadToEndAsync()
            $bootstrapErrorDrain = $bootstrap.StandardError.ReadToEndAsync()
            $bootstrap.WaitForExit()
            if ($bootstrap.ExitCode -ne 0 -or
                -not (Test-Path -LiteralPath (Join-Path $qrRuntime 'qrcode') -PathType Container)) {
                throw 'The pinned local QR dependency could not be installed.'
            }
            $bootstrapOutputDrain = $null
            $bootstrapErrorDrain = $null
        }
        finally {
            $bootstrap.Dispose()
        }
    }
    $python = (Get-Command python -ErrorAction Stop).Source
    $qrStartInfo = [Diagnostics.ProcessStartInfo]::new()
    $qrStartInfo.FileName = $python
    [void]$qrStartInfo.ArgumentList.Add('-c')
    [void]$qrStartInfo.ArgumentList.Add(
        'import sys,qrcode; qrcode.make(sys.stdin.read()).save(sys.argv[1])')
    [void]$qrStartInfo.ArgumentList.Add($OutputPath)
    $qrStartInfo.Environment['PYTHONPATH'] = $qrRuntime
    $qrStartInfo.UseShellExecute = $false
    $qrStartInfo.RedirectStandardInput = $true
    $qrStartInfo.RedirectStandardOutput = $true
    $qrStartInfo.RedirectStandardError = $true
    $qrStartInfo.CreateNoWindow = $true
    $qrProcess = [Diagnostics.Process]::new()
    $qrProcess.StartInfo = $qrStartInfo
    try {
        if (-not $qrProcess.Start()) { throw 'The temporary local QR generator did not start.' }
        $qrProcess.StandardInput.Write($Text)
        $qrProcess.StandardInput.Close()
        $qrOutputDrain = $qrProcess.StandardOutput.ReadToEndAsync()
        $qrErrorDrain = $qrProcess.StandardError.ReadToEndAsync()
        $qrProcess.WaitForExit()
        if ($qrProcess.ExitCode -ne 0) {
            throw 'The temporary local QR generator failed.'
        }
        $qrOutputDrain = $null
        $qrErrorDrain = $null
    }
    finally {
        $qrProcess.Dispose()
    }
}

function Get-Sha256Fingerprint {
    param([Parameter(Mandatory = $true)][string]$Text)

    $bytes = [Text.Encoding]::UTF8.GetBytes($Text)
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try {
        return (($sha256.ComputeHash($bytes) | ForEach-Object { $_.ToString('x2') }) -join '')
    }
    finally {
        $sha256.Dispose()
        [Array]::Clear($bytes, 0, $bytes.Length)
    }
}

function Write-WeChatQrImage {
    param(
        [Parameter(Mandatory = $true)][string]$QrDataUrl,
        [Parameter(Mandatory = $true)][string]$OutputPath
    )

    $payload = $QrDataUrl
    $dataPrefix = 'data:image/png;base64,'
    if ($payload.StartsWith($dataPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        $payload = $payload.Substring($dataPrefix.Length)
        $format = 'data-png-base64'
    }
    elseif ([Uri]::IsWellFormedUriString($payload, [UriKind]::Absolute)) {
        $format = 'absolute-uri'
    }
    else {
        $format = 'opaque-text'
    }
    if ([string]::IsNullOrWhiteSpace($payload)) {
        throw 'The device did not supply a WeChat QR image.'
    }
    if ($format -eq 'data-png-base64') {
        try {
            $qrBytes = [Convert]::FromBase64String($payload)
        }
        catch {
            throw 'The device returned invalid PNG Base64 for the WeChat QR code.'
        }
        try {
            if ($qrBytes.Length -lt 8 -or $qrBytes[0] -ne 0x89 -or
                $qrBytes[1] -ne 0x50 -or $qrBytes[2] -ne 0x4E -or
                $qrBytes[3] -ne 0x47) {
                throw 'The device returned an invalid WeChat QR PNG.'
            }
            [IO.File]::WriteAllBytes($OutputPath, $qrBytes)
        }
        finally {
            [Array]::Clear($qrBytes, 0, $qrBytes.Length)
        }
    }
    elseif ($format -eq 'absolute-uri') {
        Write-LocalQrPng -Text $payload -OutputPath $OutputPath
    }
    else {
        throw 'The device returned an unsupported WeChat QR payload format.'
    }
}

function Get-Field {
    param([AllowNull()][object]$Object, [Parameter(Mandatory = $true)][string]$Name, [AllowNull()][object]$Default = $null)

    if ($null -eq $Object -or $null -eq $Object.PSObject.Properties[$Name]) { return $Default }
    return $Object.PSObject.Properties[$Name].Value
}

function Invoke-Mcp {
    param(
        [Parameter(Mandatory = $true)][Diagnostics.Process]$Process,
        [Parameter(Mandatory = $true)][int]$Id,
        [Parameter(Mandatory = $true)][string]$Method,
        [hashtable]$Params = @{}
    )

    $request = @{ jsonrpc = '2.0'; id = $Id; method = $Method; params = $Params } | ConvertTo-Json -Compress -Depth 8
    $Process.StandardInput.WriteLine($request)
    $Process.StandardInput.Flush()
    while ($true) {
        $line = $Process.StandardOutput.ReadLine()
        if ($null -eq $line) { throw "The local Agentic-HIL service exited before $Method completed." }
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        $response = $line | ConvertFrom-Json
        if ($null -ne $response.PSObject.Properties['id'] -and [int]$response.id -eq $Id) { return $response }
    }
}

function Get-McpToolResult {
    param([Parameter(Mandatory = $true)][object]$Response, [Parameter(Mandatory = $true)][string]$ToolName)

    if ($null -ne $Response.PSObject.Properties['error']) { throw "The local Agentic-HIL tool $ToolName returned a protocol error." }
    $result = Get-Field (Get-Field $Response 'result') 'structuredContent'
    if ((Get-Field $result 'ok' $false) -ne $true) {
        throw "The local Agentic-HIL tool $ToolName failed: $(Get-Field $result 'summary' 'unspecified failure')"
    }
    return $result
}

$client = [System.Net.Http.HttpClient]::new()
$hilProcess = $null
$pairingProof = $null
$keyChars = $null
$keyBstr = [IntPtr]::Zero
$providerBytes = $null
$providerLength = 0
$providerRequest = $null
$providerStatusRequest = $null
$wechatQrRequest = $null
$wechatQrFollowupRequest = $null
$sessionRequest = $null
$serialWindow = $null
$serialSessionStarted = $false
$serialSessionStopped = $false
$mcpRequestId = 10
$mcpErrorDrain = $null
$secureKey = $null
$qrPath = Join-Path ([IO.Path]::GetTempPath()) 'companion-core-espclaw-wechat-qr.png'
try {
    # SD-backed model uploads include bounded 512-byte writes plus a complete
    # readback/hash pass. Keep ordinary provisioning responsive, but allow the
    # two pinned face assets enough time to finish on the SPI card.
    $client.Timeout = [TimeSpan]::FromSeconds($(if ($FaceModelsOnly) { 120 } else { 15 }))
    if ($selectedModeCount -eq 0) {
        $secureKey = Read-Host 'Enter a newly issued DeepSeek API key' -AsSecureString
        $keyBstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureKey)
        $keyChars = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($keyBstr).ToCharArray()
        if ($keyChars.Length -eq 0) { throw 'A DeepSeek API key is required.' }
    }

    $startInfo = [Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = $hilExecutable
    $startInfo.Arguments = 'mcp-stdio'
    $startInfo.WorkingDirectory = $root
    $startInfo.Environment['AGENTIC_HIL_CONFIG'] = $hilConfig
    $startInfo.UseShellExecute = $false
    $startInfo.RedirectStandardInput = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $startInfo.CreateNoWindow = $true
    $hilProcess = [Diagnostics.Process]::new()
    $hilProcess.StartInfo = $startInfo
    if (-not $hilProcess.Start()) { throw 'The local Agentic-HIL service did not start.' }
    $mcpErrorDrain = $hilProcess.StandardError.ReadToEndAsync()
    [void](Invoke-Mcp $hilProcess 1 'initialize' @{
        protocolVersion = '2025-06-18'
        clientInfo = @{ name = 'companion-core-local-provider-provisioner'; version = '1' }
        capabilities = @{}
    })
    $hilProcess.StandardInput.WriteLine((@{ jsonrpc = '2.0'; method = 'notifications/initialized'; params = @{} } | ConvertTo-Json -Compress))
    $hilProcess.StandardInput.Flush()
    $serialStartResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
        name = 'com_session_start'
        arguments = @{ port_id = 'esp32s3-com23-uart'; clear_buffer = $true }
    }
    $mcpRequestId++
    [void](Get-McpToolResult $serialStartResponse 'com_session_start')
    $serialSessionStarted = $true
    $serialWindow = ''
    $pairingResponse = Get-ResponseJson ($client.PostAsync("$baseUri/api/v1/session/pairing", $null).GetAwaiter().GetResult())
    if ($pairingResponse.state -ne 'PENDING' -or $pairingResponse.reason -ne 'SERIAL_PAIRING_CODE_ISSUED') {
        throw 'The device did not open a local administrator pairing window.'
    }

    $deadline = [DateTime]::UtcNow.AddSeconds($PairingTimeoutSeconds)
    do {
        $serialReadResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
            name = 'com_read'
            arguments = @{ port_id = 'esp32s3-com23-uart'; max_bytes = 4096; wait_timeout_s = 0.1 }
        }
        $mcpRequestId++
        $serialReadResult = Get-McpToolResult $serialReadResponse 'com_read'
        $serialChunk = [string](Get-Field (Get-Field $serialReadResult 'data') 'text' '')
        $serialWindow += $serialChunk
        if ($serialWindow.Length -gt 256) { $serialWindow = $serialWindow.Substring($serialWindow.Length - 256) }
        $pairingMatch = [regex]::Match($serialWindow, 'administrator pairing code=([0-9]{8}) channel=serial-only')
        if ($pairingMatch.Success) { $pairingProof = $pairingMatch.Groups[1].Value }
        $serialChunk = $null
    } while ($null -eq $pairingProof -and [DateTime]::UtcNow -lt $deadline)
    if ($null -eq $pairingProof) { throw 'The device did not emit a local pairing proof before the timeout.' }

    if ($PairingProbeOnly) {
        $serialStopResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
            name = 'com_session_stop'
            arguments = @{ port_id = 'esp32s3-com23-uart' }
        }
        $mcpRequestId++
        $serialStopResult = Get-McpToolResult $serialStopResponse 'com_session_stop'
        if ((Get-Field $serialStopResult 'safe_state_confirmed' $false) -ne $true -or
            (Get-Field $serialStopResult 'lease_state' '') -ne 'released') {
            throw 'The local Agentic-HIL service did not confirm that COM23 was safely released.'
        }
        $serialSessionStopped = $true
        Write-Host 'PASS: local serial pairing marker captured and COM23 released safely.'
        return
    }

    $sessionRequest = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Post, "$baseUri/api/v1/session")
    $sessionRequest.Headers.Add('X-Companion-Administrator-Pairing-Code', $pairingProof)
    $sessionRequest.Content = [System.Net.Http.StringContent]::new('{"role":"administrator"}', [Text.Encoding]::UTF8, 'application/json')
    $session = Get-ResponseJson ($client.SendAsync($sessionRequest).GetAwaiter().GetResult())
    if ($session.state -ne 'ACCEPTED' -or [uint32]$session.sessionId -eq 0 -or $session.role -ne 'administrator') {
        throw 'The device rejected the local administrator pairing proof.'
    }
    $administratorSessionId = [uint32]$session.sessionId

    if ($FaceModelsOnly) {
        $request = $null
        $models = @(
            @{ Uri = '/api/v1/face/model/landmark-msr'; Path = Join-Path $root 'artifacts\s3\local-face-recognition-runtime-20260905\official-landmark-models\human_face_detect_msr_s8_v1.espdl'; Bytes = 61168L; Sha256 = 'AB705D4B831EEAE9FF21FABFE4471AFFAE1006A4A2C273DE022BAC26DB4DF973' },
            @{ Uri = '/api/v1/face/model/landmark-mnp'; Path = Join-Path $root 'artifacts\s3\local-face-recognition-runtime-20260905\official-landmark-models\human_face_detect_mnp_s8_v1.espdl'; Bytes = 129968L; Sha256 = 'E981FE2107281F25E8C54F5F091C1037C8343A9E23F4C51FCC22BD37728C0157' },
            @{ Uri = '/api/v1/face/model/feature'; Path = Join-Path $root 'artifacts\s3\face-recognition-feasibility-20260905\model-catalog\human_face_feat_mfn_s8_v1.espdl'; Bytes = 1295168L; Sha256 = '6DBAB04EE99124E26EE931C8980595829D9133B043695FBF6CE6CA593C772E95' }
        )
        foreach ($model in $models) {
            if (-not (Test-Path -LiteralPath $model.Path -PathType Leaf)) { throw "Face model is missing: $($model.Path)" }
            $item = Get-Item -LiteralPath $model.Path
            if ($item.Length -ne $model.Bytes -or (Get-FileHash -LiteralPath $model.Path -Algorithm SHA256).Hash -ne $model.Sha256) {
                throw "Face model integrity check failed: $($model.Path)"
            }
            $bytes = [IO.File]::ReadAllBytes($model.Path)
            try {
                $request = $null
                $request = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Post, "$baseUri$($model.Uri)")
                $request.Headers.Add('X-Companion-Session-Id', [string]$administratorSessionId)
                $request.Content = [System.Net.Http.ByteArrayContent]::new($bytes)
                $request.Content.Headers.ContentType = [System.Net.Http.Headers.MediaTypeHeaderValue]::Parse('application/octet-stream')
                $response = Get-ResponseJson ($client.SendAsync($request).GetAwaiter().GetResult())
                if ($response.state -ne 'DEPLOYED' -or $response.reason -ne 'OK') { throw "Face model deployment was rejected: $($model.Uri)" }
            }
            finally {
                if ($null -ne $request) { $request.Dispose() }
                [Array]::Clear($bytes, 0, $bytes.Length)
            }
        }
        $serialStopResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
            name = 'com_session_stop'; arguments = @{ port_id = 'esp32s3-com23-uart' }
        }
        $serialStopResult = Get-McpToolResult $serialStopResponse 'com_session_stop'
        if ((Get-Field $serialStopResult 'safe_state_confirmed' $false) -ne $true -or
            (Get-Field $serialStopResult 'lease_state' '') -ne 'released') { throw 'The local Agentic-HIL service did not confirm that COM23 was safely released.' }
        $serialSessionStopped = $true
        Write-Host 'PASS: all three pinned face models deployed and COM23 released safely.'
        return
    }

    if ($ProviderStatusOnly) {
        $providerStatusRequest = [System.Net.Http.HttpRequestMessage]::new(
            [System.Net.Http.HttpMethod]::Get, "$baseUri/api/v1/espclaw/provider/config")
        $providerStatusRequest.Headers.Add('X-Companion-Session-Id', [string]$administratorSessionId)
        $providerStatus = Get-ResponseJson ($client.SendAsync($providerStatusRequest).GetAwaiter().GetResult())
        $statusSerialStopResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
            name = 'com_session_stop'
            arguments = @{ port_id = 'esp32s3-com23-uart' }
        }
        $mcpRequestId++
        $statusSerialStopResult = Get-McpToolResult $statusSerialStopResponse 'com_session_stop'
        if ((Get-Field $statusSerialStopResult 'safe_state_confirmed' $false) -ne $true -or
            (Get-Field $statusSerialStopResult 'lease_state' '') -ne 'released') {
            throw 'The local Agentic-HIL service did not confirm that COM23 was safely released.'
        }
        $serialSessionStopped = $true
        Write-Host ('Provider status: LLM={0}; WeChat={1}; restartRequired={2}.' -f
            [bool]$providerStatus.llmConfigured,
            [bool]$providerStatus.wechatConfigured,
            [bool]$providerStatus.restartRequired)
        return
    }

    if ($WeChatQrStart -or $WeChatQrStatus) {
        $wechatMethod = if ($WeChatQrStart) {
            [System.Net.Http.HttpMethod]::Post
        }
        else {
            [System.Net.Http.HttpMethod]::Get
        }
        $wechatQrRequest = [System.Net.Http.HttpRequestMessage]::new(
            $wechatMethod, "$baseUri/api/v1/espclaw/wechat/qr")
        $wechatQrRequest.Headers.Add('X-Companion-Session-Id', [string]$administratorSessionId)
        if ($WeChatQrStart) {
            $wechatQrRequest.Content = [System.Net.Http.StringContent]::new(
                '{"force":true}', [Text.Encoding]::UTF8, 'application/json')
        }
        $wechatQr = Get-ResponseJson ($client.SendAsync($wechatQrRequest).GetAwaiter().GetResult())
        if ((Get-Field $wechatQr 'ok' $false) -ne $true) {
            throw 'The device did not return a valid official WeChat QR status.'
        }
        if ($WeChatQrStart) {
            $initialQrDataUrl = [string](Get-Field $wechatQr 'qr_data_url' '')
            $lastWechatQrFingerprint = Get-Sha256Fingerprint -Text $initialQrDataUrl
            Write-WeChatQrImage -QrDataUrl $initialQrDataUrl -OutputPath $qrPath
            $initialQrDataUrl = $null
            Write-Host ("WeChat QR ready: {0}; status={1}; active={2}." -f
                $qrPath, [string](Get-Field $wechatQr 'status' 'unknown'),
                [bool](Get-Field $wechatQr 'active' $false))
            [Console]::Out.Flush()

            $lastWechatStatus = [string](Get-Field $wechatQr 'status' 'unknown')
            $wechatDeadline = [DateTime]::UtcNow.AddMinutes(14)
            $wechatResetObserved = $false
            $consecutiveWechatUnauthorized = 0
            while (-not [bool](Get-Field $wechatQr 'persisted' $false) -and
                   [DateTime]::UtcNow -lt $wechatDeadline) {
                [Threading.Tasks.Task]::Delay(1000).GetAwaiter().GetResult()
                $wechatSerialReadResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
                    name = 'com_read'
                    arguments = @{ port_id = 'esp32s3-com23-uart'; max_bytes = 4096; wait_timeout_s = 0.05 }
                }
                $mcpRequestId++
                $wechatSerialReadResult = Get-McpToolResult $wechatSerialReadResponse 'com_read'
                $wechatSerialText = [string](Get-Field (Get-Field $wechatSerialReadResult 'data') 'text' '')
                if ($wechatSerialText -match 'ESP-ROM:esp32s3|rst:0x|boot:0x') {
                    $wechatResetObserved = $true
                }
                $wechatSerialText = $null
                if ($null -ne $wechatQrFollowupRequest) {
                    $wechatQrFollowupRequest.Dispose()
                }
                $wechatQrFollowupRequest = [System.Net.Http.HttpRequestMessage]::new(
                    [System.Net.Http.HttpMethod]::Get, "$baseUri/api/v1/espclaw/wechat/qr")
                $wechatQrFollowupRequest.Headers.Add('X-Companion-Session-Id',
                                                      [string]$administratorSessionId)
                try {
                    $wechatQrResponse = $client.SendAsync($wechatQrFollowupRequest).GetAwaiter().GetResult()
                    if ([int]$wechatQrResponse.StatusCode -eq 503) {
                        $wechatQrResponse.Dispose()
                        $consecutiveWechatUnauthorized = 0
                        continue
                    }
                    if ([int]$wechatQrResponse.StatusCode -eq 401) {
                        $wechatQrResponse.Dispose()
                        $consecutiveWechatUnauthorized++
                        if ($consecutiveWechatUnauthorized -le 3) {
                            [Threading.Tasks.Task]::Delay(250).GetAwaiter().GetResult()
                            continue
                        }
                        throw 'The protected WeChat QR endpoint rejected four consecutive requests.'
                    }
                    $wechatQr = Get-ResponseJson $wechatQrResponse
                    $wechatQrResponse.Dispose()
                    $consecutiveWechatUnauthorized = 0
                }
                catch [System.Threading.Tasks.TaskCanceledException] {
                    continue
                }
                catch {
                    throw "WeChat QR status request failed; resetObserved=$wechatResetObserved; $($_.Exception.Message)"
                }
                $currentQrDataUrl = [string](Get-Field $wechatQr 'qr_data_url' '')
                $currentWechatQrFingerprint = Get-Sha256Fingerprint -Text $currentQrDataUrl
                if ($currentWechatQrFingerprint -ne $lastWechatQrFingerprint) {
                    Write-WeChatQrImage -QrDataUrl $currentQrDataUrl -OutputPath $qrPath
                    Write-Host ("WeChat QR refreshed: {0}; status={1}; active={2}." -f
                        $qrPath, [string](Get-Field $wechatQr 'status' 'unknown'),
                        [bool](Get-Field $wechatQr 'active' $false))
                    [Console]::Out.Flush()
                    $lastWechatQrFingerprint = $currentWechatQrFingerprint
                }
                $currentQrDataUrl = $null
                $currentWechatQrFingerprint = $null
                $currentWechatStatus = [string](Get-Field $wechatQr 'status' 'unknown')
                if ($currentWechatStatus -ne $lastWechatStatus) {
                    Write-Host ("WeChat QR progress: status={0}; completed={1}; persisted={2}." -f
                        $currentWechatStatus,
                        [bool](Get-Field $wechatQr 'completed' $false),
                        [bool](Get-Field $wechatQr 'persisted' $false))
                    [Console]::Out.Flush()
                    $lastWechatStatus = $currentWechatStatus
                }
                if (-not [bool](Get-Field $wechatQr 'active' $false) -and
                    -not [bool](Get-Field $wechatQr 'completed' $false)) {
                    break
                }
            }
        }

        $wechatSerialStopResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
            name = 'com_session_stop'
            arguments = @{ port_id = 'esp32s3-com23-uart' }
        }
        $mcpRequestId++
        $wechatSerialStopResult = Get-McpToolResult $wechatSerialStopResponse 'com_session_stop'
        if ((Get-Field $wechatSerialStopResult 'safe_state_confirmed' $false) -ne $true -or
            (Get-Field $wechatSerialStopResult 'lease_state' '') -ne 'released') {
            throw 'The local Agentic-HIL service did not confirm that COM23 was safely released.'
        }
        $serialSessionStopped = $true
        if ($WeChatQrStart) {
            $persisted = [bool](Get-Field $wechatQr 'persisted' $false)
            $persistenceState = [string](Get-Field $wechatQr 'persistence_state' 'unknown')
            if ($persisted -and (Test-Path -LiteralPath $qrPath -PathType Leaf)) {
                [IO.File]::Delete($qrPath)
            }
            if (-not $persisted -or $persistenceState -ne 'PERSISTED') {
                throw ("WeChat QR login did not reach durable persistence (status={0}; completed={1}; persistenceState={2}; resetObserved={3})." -f
                    [string](Get-Field $wechatQr 'status' 'unknown'),
                    [bool](Get-Field $wechatQr 'completed' $false), $persistenceState,
                    $wechatResetObserved)
            }
            Write-Host 'PASS: official WeChat login confirmed and persisted; COM23 released safely.'
        }
        else {
            $persisted = [bool](Get-Field $wechatQr 'persisted' $false)
            if ($persisted -and (Test-Path -LiteralPath $qrPath -PathType Leaf)) {
                [IO.File]::Delete($qrPath)
            }
            Write-Host ("WeChat QR status: status={0}; active={1}; completed={2}; persisted={3}; state={4}." -f
                [string](Get-Field $wechatQr 'status' 'unknown'),
                [bool](Get-Field $wechatQr 'active' $false),
                [bool](Get-Field $wechatQr 'completed' $false), $persisted,
                [string](Get-Field $wechatQr 'persistence_state' 'unknown'))
        }
        return
    }

    $providerStream = [IO.MemoryStream]::new()
    $providerWriter = [Text.Json.Utf8JsonWriter]::new($providerStream)
    $providerWriter.WriteStartObject()
    $providerWriter.WriteString('llm_api_key', [string]::new($keyChars))
    $providerWriter.WriteString('llm_backend_type', 'openai_compatible')
    $providerWriter.WriteString('llm_model', 'deepseek-chat')
    $providerWriter.WriteString('llm_base_url', 'https://api.deepseek.com')
    $providerWriter.WriteString('llm_auth_type', 'bearer')
    $providerWriter.WriteString('llm_max_tokens_field', 'max_completion_tokens')
    $providerWriter.WriteString('llm_supports_tools', 'true')
    $providerWriter.WriteString('llm_supports_vision', 'true')
    $providerWriter.WriteString('llm_default_image_max_bytes', '524288')
    $providerWriter.WriteEndObject()
    $providerWriter.Flush()
    $providerBytes = $providerStream.GetBuffer()
    $providerLength = [int]$providerStream.Length
    $providerWriter.Dispose()
    $providerStream.Dispose()
    $providerRequest = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Post, "$baseUri/api/v1/espclaw/provider/config")
    $providerRequest.Headers.Add('X-Companion-Session-Id', [string]$administratorSessionId)
    $providerRequest.Content = [System.Net.Http.ByteArrayContent]::new($providerBytes, 0, $providerLength)
    $providerRequest.Content.Headers.ContentType = [System.Net.Http.Headers.MediaTypeHeaderValue]::new('application/json')
    $provider = Get-ResponseJson ($client.SendAsync($providerRequest).GetAwaiter().GetResult())
    [Array]::Clear($providerBytes, 0, $providerBytes.Length)
    $providerLength = 0
    if ($provider.state -ne 'QUEUED') { throw 'The device did not queue the provider configuration.' }
    $providerSerialStopResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
        name = 'com_session_stop'
        arguments = @{ port_id = 'esp32s3-com23-uart' }
    }
    $mcpRequestId++
    $providerSerialStopResult = Get-McpToolResult $providerSerialStopResponse 'com_session_stop'
    if ((Get-Field $providerSerialStopResult 'safe_state_confirmed' $false) -ne $true -or
        (Get-Field $providerSerialStopResult 'lease_state' '') -ne 'released') {
        throw 'The local Agentic-HIL service did not confirm that COM23 was safely released.'
    }
    $serialSessionStopped = $true
    Write-Host 'Provider configuration queued. Restart the S3 board once, then test a normal WeChat ClawBot message.'
}
finally {
    if (Test-Path -LiteralPath $qrPath -PathType Leaf) {
        try { [IO.File]::Delete($qrPath) } catch {}
    }
    if ($null -ne $providerBytes) { [Array]::Clear($providerBytes, 0, $providerBytes.Length) }
    if ($null -ne $providerRequest) { $providerRequest.Dispose() }
    if ($null -ne $providerStatusRequest) { $providerStatusRequest.Dispose() }
    if ($null -ne $wechatQrRequest) { $wechatQrRequest.Dispose() }
    if ($null -ne $wechatQrFollowupRequest) { $wechatQrFollowupRequest.Dispose() }
    if ($null -ne $sessionRequest) { $sessionRequest.Dispose() }
    $serialWindow = $null
    Clear-ManagedChars $keyChars
    $secureKey = $null
    if ($keyBstr -ne [IntPtr]::Zero) { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($keyBstr) }
    if ($null -ne $pairingProof) { $pairingProof = $null }
    if ($serialSessionStarted -and -not $serialSessionStopped -and $null -ne $hilProcess -and -not $hilProcess.HasExited) {
        try {
            $stopResponse = Invoke-Mcp $hilProcess $mcpRequestId 'tools/call' @{
                name = 'com_session_stop'
                arguments = @{ port_id = 'esp32s3-com23-uart' }
            }
            [void](Get-McpToolResult $stopResponse 'com_session_stop')
            $serialSessionStopped = $true
        }
        catch {}
    }
    if ($null -ne $hilProcess) {
        try {
            if (-not $hilProcess.HasExited) {
                $hilProcess.StandardInput.Close()
                if (-not $hilProcess.WaitForExit(5000)) { $hilProcess.Kill(); $hilProcess.WaitForExit() }
            }
        }
        catch {}
        $mcpErrorDrain = $null
        $hilProcess.Dispose()
    }
    $client.Dispose()
}
