[CmdletBinding()]
param(
    [string]$AdapterSourcePath = (Join-Path $PSScriptRoot '..\target\espclaw_official_adapter.c'),
    [string]$MainSourcePath = (Join-Path $PSScriptRoot '..\target\main.c'),
    [string]$ClawCoreCmakePath = (Join-Path $PSScriptRoot '..\components\claw_core\CMakeLists.txt'),
    [string]$RootCmakePath = (Join-Path $PSScriptRoot '..\CMakeLists.txt'),
    [string]$RegistrySourcePath = (Join-Path $PSScriptRoot '..\components\claw_cap\src\claw_cap.c')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$adapter = Get-Content -LiteralPath $AdapterSourcePath -Raw
$main = Get-Content -LiteralPath $MainSourcePath -Raw
$clawCoreCmake = Get-Content -LiteralPath $ClawCoreCmakePath -Raw
$rootCmake = Get-Content -LiteralPath $RootCmakePath -Raw
$registry = Get-Content -LiteralPath $RegistrySourcePath -Raw

$statusDescriptor = [regex]::Match($adapter, '(?s)\.id\s*=\s*"status\.get"\s*,(?<body>.*?)\.execute\s*=\s*status_get_execute\s*,')
if (-not $statusDescriptor.Success) {
    throw 'Internal status.get must retain its read-only status_get_execute binding.'
}
$publishedName = [regex]::Match($statusDescriptor.Groups['body'].Value, '\.name\s*=\s*"(?<name>[^"]+)"').Groups['name'].Value
if ($publishedName -cnotmatch '^[A-Za-z0-9_-]{1,64}$') {
    throw "Provider rejects published function name '$publishedName': expected 1-64 ASCII letters, digits, underscores or hyphens."
}
if ($publishedName -cne 'status_get') {
    throw 'The companion status capability must publish the stable status_get function name.'
}
if ($registry -notmatch 'cJSON_AddStringToObject\(item,\s*"name",\s*slot->descriptor\.name\)' -or
    $registry -notmatch 'strcmp\(slot->descriptor\.name,\s*id_or_name\)\s*==\s*0') {
    throw 'The official registry must export and dispatch the descriptor name.'
}
if ($statusDescriptor.Groups['body'].Value -notmatch 'CLAW_CAP_FLAG_CALLABLE_BY_LLM\s*\|\s*CLAW_CAP_FLAG_ROOT_AGENT_ONLY' -or
    $adapter -notmatch 'ctx->caller\s*!=\s*CLAW_CAP_CALLER_ROOT_AGENT' -or
    $adapter -notmatch 'empty_object\s*=\s*cJSON_IsObject\(input\)\s*&&\s*input->child\s*==\s*NULL') {
    throw 'Published status_get must remain root-agent-only and reject arguments.'
}

$requiredAdapterPatterns = @(
    '"companion_core"',
    '"status.get"',
    'CLAW_CAP_FLAG_CALLABLE_BY_LLM\s*\|\s*CLAW_CAP_FLAG_ROOT_AGENT_ONLY',
    'app_capabilities_register_external_group',
    'companion_s3_espclaw_official_bind_status_provider',
    'companion_s3_espclaw_official_read_status',
    'app_claw_start'
)
foreach ($pattern in $requiredAdapterPatterns) {
    if ($adapter -notmatch $pattern) {
        throw "Official ESP-Claw root capability contract is missing: $pattern"
    }
}
if ($adapter.IndexOf('app_capabilities_register_external_group') -gt
    $adapter.IndexOf('app_claw_start')) {
    throw 'companion_core must be registered before app_claw_start.'
}
if ($adapter -match 'current_length\s*==\s*0U\s*\|\|\s*config_has_group') {
    throw 'Empty capability configuration is reported as accepted without inserting companion_core.'
}
if ($adapter -notmatch 'if\s*\(current_length\s*==\s*0U\)\s*\{[\s\S]*?memcpy\s*\(configured,\s*group,\s*group_length\s*\+\s*1U\)') {
    throw 'Empty capability configuration does not explicitly select companion_core.'
}
if ($main -notmatch 'companion_s3_espclaw_official_bind_status_provider') {
    throw 'main.c does not bind the target-owned read-only status provider.'
}
if ($main -notmatch 'u5_uart_ready\s*\?\s*"uart-ready"\s*:\s*"unavailable"') {
    throw 'Read-only status does not distinguish UART backend readiness from a proven U5 connection.'
}
if ($main -match 'u5_uart_ready\s*\?\s*"connected"') {
    throw 'Read-only status overstates UART backend readiness as a proven U5 connection.'
}
if ($clawCoreCmake -notmatch 'set\s*\(\s*CLAW_S3_REPOSITORY\s+"\$\{CMAKE_CURRENT_LIST_DIR\}/\.\./\.\."\s*\)') {
    throw 'ESP-Claw firmware version does not derive from the independent S3 repository root.'
}
if ($clawCoreCmake -notmatch 'git\s+-C\s+"\$\{CLAW_S3_REPOSITORY\}"\s+describe\s+--always\s+--tags') {
    throw 'ESP-Claw firmware version does not resolve the independent S3 repository revision.'
}
if ($clawCoreCmake -notmatch 'git\s+-C\s+"\$\{CLAW_S3_REPOSITORY\}"\s+diff\s+--ignore-cr-at-eol\s+--quiet') {
    throw 'ESP-Claw firmware version does not distinguish semantic changes from CRLF-only normalization.'
}
if ($clawCoreCmake -notmatch 'git\s+-C\s+"\$\{CLAW_S3_REPOSITORY\}"\s+diff\s+--cached\s+--ignore-cr-at-eol\s+--quiet') {
    throw 'ESP-Claw firmware version does not inspect staged semantic changes.'
}
if ($clawCoreCmake -notmatch 'string\s*\(\s*APPEND\s+CLAW_GIT_VERSION\s+"-dirty"\s*\)') {
    throw 'ESP-Claw firmware version does not retain dirty identity for semantic changes.'
}
if ($clawCoreCmake -match 'CMAKE_CURRENT_LIST_DIR\}/\.\./\.\./\.\."\s+describe') {
    throw 'ESP-Claw firmware version incorrectly derives from the integration workspace state.'
}
if ($rootCmake -notmatch 'set\s*\(\s*COMPANION_S3_REPOSITORY\s+"\$\{CMAKE_CURRENT_LIST_DIR\}"\s*\)') {
    throw 'ESP-IDF application descriptor does not derive its identity from the independent S3 repository root.'
}
if ($rootCmake -notmatch 'COMMAND\s+git\s+-C\s+"\$\{COMPANION_S3_REPOSITORY\}"\s+describe\s+--always\s+--tags') {
    throw 'ESP-IDF application descriptor does not resolve the independent S3 repository revision.'
}
if ($rootCmake -notmatch 'COMMAND\s+git\s+-C\s+"\$\{COMPANION_S3_REPOSITORY\}"\s+diff\s+--ignore-cr-at-eol\s+--quiet') {
    throw 'ESP-IDF application descriptor does not distinguish semantic changes from CRLF-only normalization.'
}
if ($rootCmake -notmatch 'if\s*\(\s*NOT\s+COMPANION_S3_WORKTREE_SEMANTIC_DIFF\s+EQUAL\s+0\s+OR\s+NOT\s+COMPANION_S3_INDEX_SEMANTIC_DIFF\s+EQUAL\s+0\s*\)') {
    throw 'ESP-IDF application descriptor does not retain dirty identity for semantic changes.'
}

Write-Output 'PASS: official ESP-Claw publishes provider-compatible status_get with internal status.get and root-only read-only dispatch.'
