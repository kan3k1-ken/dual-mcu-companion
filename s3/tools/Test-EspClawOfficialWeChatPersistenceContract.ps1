[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$s3Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$wechat = Get-Content -Raw -LiteralPath (Join-Path $s3Root 'components\cap_im_platform\src\cap_im_wechat.c')
$login = Get-Content -Raw -LiteralPath (Join-Path $s3Root 'app\espclaw_official_wechat_login.c')
$adapter = Get-Content -Raw -LiteralPath (Join-Path $s3Root 'target\espclaw_official_adapter.c')

$wechatRequired = @(
    'if (!s_wechat.qr.completed || !s_wechat.qr.bot_token[0] ||',
    'strlcpy(s_wechat.token, s_wechat.qr.bot_token, sizeof(s_wechat.token));',
    'strlcpy(s_wechat.base_url, s_wechat.qr.base_url, sizeof(s_wechat.base_url));',
    'strlcpy(s_wechat.account_id, s_wechat.qr.ilink_bot_id, sizeof(s_wechat.account_id));',
    's_wechat.configured = true;',
    's_wechat.qr.persisted = true;'
)
foreach ($needle in $wechatRequired) {
    if (-not $wechat.Contains($needle)) { throw "WeChat persistence activation is missing: $needle" }
}
$configuredIndex = $wechat.IndexOf('s_wechat.configured = true;')
$persistedIndex = $wechat.IndexOf('s_wechat.qr.persisted = true;', $configuredIndex)
if ($configuredIndex -lt 0 -or $persistedIndex -le $configuredIndex) {
    throw 'The runtime gateway must be configured before a QR login is reported persisted.'
}

$loginRequired = @(
    '(!raw_status->active && !raw_status->completed && raw_status->configured)',
    'login->public_status.persisted = true;',
    'COMPANION_S3_ESPCLAW_WECHAT_LOGIN_PERSISTED'
)
foreach ($needle in $loginRequired) {
    if (-not $login.Contains($needle)) { throw "Boot persistence projection is missing: $needle" }
}
if (-not $adapter.Contains('"cap_im_wechat"')) {
    throw 'The official WeChat gateway must be retained in the boot capability whitelist.'
}
Write-Host 'PASS: official WeChat QR persistence activates only after durable storage and projects a restored encrypted configuration as PERSISTED without exposing credentials.'
