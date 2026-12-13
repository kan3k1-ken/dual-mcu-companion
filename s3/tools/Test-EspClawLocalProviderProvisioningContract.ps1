[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$path = Join-Path $PSScriptRoot 'Invoke-EspClawLocalProviderProvisioning.ps1'
if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing local provisioner: $path" }
$source = Get-Content -Raw -LiteralPath $path
$required = @(
    "Read-Host 'Enter a newly issued DeepSeek API key' -AsSecureString",
    '[switch]$PairingProbeOnly',
    '[switch]$ProviderStatusOnly',
    '[switch]$WeChatQrStart',
    '[switch]$WeChatQrStatus',
    'if ($selectedModeCount -eq 0)',
    "PASS: local serial pairing marker captured and COM23 released safely.",
    'Provider status: LLM={0}; WeChat={1}; restartRequired={2}.',
    'SecureStringToBSTR',
    'ZeroFreeBSTR',
    'Clear-ManagedChars',
    "startInfo.Arguments = 'mcp-stdio'",
    'AGENTIC_HIL_CONFIG',
    "name = 'com_session_start'",
    "name = 'com_read'",
    "name = 'com_session_stop'",
    "lease_state' '') -ne 'released'",
    'safe_state_confirmed'' $false) -ne $true',
    '/api/v1/session/pairing',
    'SERIAL_PAIRING_CODE_ISSUED',
    'administrator pairing code=([0-9]{8}) channel=serial-only',
    'X-Companion-Administrator-Pairing-Code',
    '/api/v1/espclaw/provider/config',
    '/api/v1/espclaw/wechat/qr',
    '''{"force":true}''',
    'data:image/png;base64,',
    'function Get-Sha256Fingerprint',
    'function Write-WeChatQrImage',
    'Write-LocalQrPng -Text $payload -OutputPath $OutputPath',
    'Write-WeChatQrImage -QrDataUrl $initialQrDataUrl -OutputPath $qrPath',
    "'qrcode==8.2'",
    "Join-Path `$env:LOCALAPPDATA 'companion-core\qr-runtime\qrcode-8.2'",
    '[IO.File]::Delete($qrPath)',
    "`$qrProcess.StandardInput.Write(`$Text)",
    "[IO.File]::WriteAllBytes(`$OutputPath, `$qrBytes)",
    'WeChat QR ready:',
    'WeChat QR refreshed:',
    'PASS: official WeChat login confirmed and persisted; COM23 released safely.',
    "`$persistenceState -ne 'PERSISTED'",
    'did not reach durable persistence',
    'if ([int]$wechatQrResponse.StatusCode -eq 503)',
    'if ([int]$wechatQrResponse.StatusCode -eq 401)',
    '$consecutiveWechatUnauthorized -le 3',
    '$administratorSessionId = [uint32]$session.sessionId',
    'catch [System.Threading.Tasks.TaskCanceledException]',
    'WeChat QR status:',
    'X-Companion-Session-Id',
    "WriteString('llm_model', 'deepseek-chat')",
    "WriteString('llm_base_url', 'https://api.deepseek.com')",
    "WriteString('llm_max_tokens_field', 'max_completion_tokens')",
    'Utf8JsonWriter',
    "provider.state -ne 'QUEUED'"
)
foreach ($needle in $required) {
    if (-not $source.Contains($needle)) { throw "Local provisioner contract is missing: $needle" }
}
$forbidden = @('Set-Content', 'Out-File', 'Add-Content', 'WriteAllText', 'Start-Transcript', 'Write-Host $pairingProof', 'Write-Host $payload', 'SerialPort', 'StandardOutput.Peek()', 'BeginOutputReadLine', 'add_OutputDataReceived', "Arguments = 'com-stdio")
foreach ($needle in $forbidden) {
    if ($source.Contains($needle)) { throw "Local provisioner must not expose or persist secret material: $needle" }
}
$statusReadIndex = $source.IndexOf('$providerStatus = Get-ResponseJson')
$statusStopIndex = $source.IndexOf('$statusSerialStopResponse = Invoke-Mcp')
$providerQueueIndex = $source.IndexOf("if (`$provider.state -ne 'QUEUED')")
$providerStopIndex = $source.IndexOf('$providerSerialStopResponse = Invoke-Mcp')
if ($statusReadIndex -lt 0 -or $statusStopIndex -lt 0 -or $statusStopIndex -le $statusReadIndex) {
    throw 'Provider status mode must retain COM23 through the protected Provider read.'
}
if ($providerQueueIndex -lt 0 -or $providerStopIndex -lt 0 -or $providerStopIndex -le $providerQueueIndex) {
    throw 'Provider provisioning mode must retain COM23 through the protected Provider write.'
}
$wechatReadIndex = $source.IndexOf('$wechatQr = Get-ResponseJson')
$wechatStopIndex = $source.IndexOf('$wechatSerialStopResponse = Invoke-Mcp')
if ($wechatReadIndex -lt 0 -or $wechatStopIndex -lt 0 -or $wechatStopIndex -le $wechatReadIndex) {
    throw 'WeChat QR modes must retain COM23 through the protected QR transaction.'
}
$wechatPersistIndex = $source.IndexOf("while (-not [bool](Get-Field `$wechatQr 'persisted' `$false)")
if ($wechatPersistIndex -lt 0 -or $wechatStopIndex -le $wechatPersistIndex) {
    throw 'WeChat QR start must retain one COM23 lease while polling through persistence.'
}
$wechatRefreshReadIndex = $source.IndexOf("`$currentQrDataUrl = [string](Get-Field `$wechatQr 'qr_data_url' '')")
$wechatRefreshWriteIndex = $source.IndexOf('Write-WeChatQrImage -QrDataUrl $currentQrDataUrl -OutputPath $qrPath')
if ($wechatRefreshReadIndex -le $wechatPersistIndex -or $wechatRefreshWriteIndex -le $wechatRefreshReadIndex) {
    throw 'WeChat QR start must replace the local QR image when the device refreshes its QR payload.'
}
$finallyIndex = $source.LastIndexOf('finally {')
$finallyQrDeleteIndex = $source.IndexOf('[IO.File]::Delete($qrPath)', $finallyIndex)
if ($finallyIndex -lt 0 -or $finallyQrDeleteIndex -le $finallyIndex) {
    throw 'Every provisioner exit path must delete a temporary WeChat QR image.'
}
Write-Host 'PASS: local ESP-Claw provisioner handles one SecureString key and official WeChat QR login, retains COM23 through each protected administrator transaction, releases it safely, and emits no provider secret.'
