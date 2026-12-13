[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts/s3/cota-explicit-install-request-20261001/focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_install_request.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$lines = [Collections.Generic.List[string]]::new()

function Function-Body([string]$Source, [string]$Name) {
    $match = [regex]::Match($Source, '(?ms)^(?:static )?(?:bool|void|esp_err_t|companion_s3_ota_target_gate_t)\s+' + $Name + '\s*\([^;{]*\)\s*\{(?<body>.*?)^\}')
    if (-not $match.Success) { throw "Missing target function: $Name" }
    return $match.Groups['body'].Value
}
$main = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/main.c') -Raw
$http = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/lan_http_server.c') -Raw
$healthOwnerSource = Get-Content -LiteralPath (Join-Path $projectRoot 's3/app/s3_cota_u5_health_owner.c') -Raw
$activeSnapshot = Function-Body $main 'cota_u5_snapshot_expected'
$snapshotRead = Function-Body $main 'cota_u5_snapshot_request_expected'
$successorSnapshot = Function-Body $main 'cota_successor_snapshot_expected'
$snapshotPolicy = Function-Body $main 'cota_u5_snapshot_build_expected'
if ($activeSnapshot -notmatch 'cota_u5_snapshot_build_expected\(expected, false\)' -or
    $activeSnapshot -match 'cota_u5_snapshot_request_expected|cota_successor_snapshot_expected' -or
    $snapshotRead -notmatch 'cota_successor_snapshot_expected\(expected\)' -or
    $successorSnapshot -notmatch 'cota_u5_snapshot_build_expected\(expected, true\)' -or
    $successorSnapshot -notmatch 'expected->phase = COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;' -or
    $snapshotPolicy -notmatch 'observe_completed != \(joint_ota\.record\.stage == COMPANION_JOINT_OTA_COMPLETED\)' -or
    $snapshotPolicy -notmatch 'decision_committed && !observe_completed') {
    throw 'Terminal SNAPSHOT must remain observational and must not publish OTA decision authority'
}
foreach ($name in @('cota_install_try_commit', 'cota_power_ready_try_commit')) {
    $body = Function-Body $main $name
    if ($body -notmatch 'facts\.authorized\s*=\s*cota_install_authorized\(facts\.now_ms\)' -or
        $body -notmatch 'cota_u5_health_facts\(now_ms,\s*&stable_power,\s*&u5_safe,\s*&u5_healthy\)' -or
        $body -notmatch '\.u5_safe\s*=\s*u5_safe' -or $body -notmatch '\.stable_power\s*=\s*stable_power' -or
        $body -notmatch 'cota_install_candidate_verification_facts\(&s3_candidate_verified,\s*&u5_candidate_verified\)' -or
        $body -notmatch '\.s3_candidate_verified\s*=\s*s3_candidate_verified' -or
        $body -notmatch '\.u5_candidate_verified\s*=\s*u5_candidate_verified') {
        throw "Exact package-verification facts or independent physical gates changed: $name"
    }
}
$healthFacts = Function-Body $main 'cota_u5_health_facts'
if ($healthFacts -notmatch 'cota_u5_snapshot_expected\(&snapshot_expected\)' -or
    $healthFacts -notmatch 'cota_u5_health_expected\(&expected\)' -or
    $healthFacts -notmatch '(?s)companion_s3_cota_u5_health_owner_write_permissions\(\s*&cota_u5_health_owner,\s*&cota_u5_snapshot_owner,\s*&expected,\s*now_ms,\s*&snapshot_expected,\s*stable_power,\s*u5_safe,\s*u5_healthy\)') {
    throw 'Write permissions must come from exact current HEALTH and SNAPSHOT owner expectations'
}
$writePermissions = Function-Body $healthOwnerSource 'companion_s3_cota_u5_health_owner_write_permissions'
if ($writePermissions -notmatch '(?s)companion_s3_cota_u5_health_owner_facts\(\s*owner,\s*snapshot_owner,\s*expected,\s*now_ms,\s*snapshot_expected,\s*power_write_permitted,\s*safe_write_permitted,\s*u5_healthy\)' -or
    $writePermissions -notmatch '(?s)companion_s3_cota_u5_health_write_permissions\(\s*&owner->health,\s*power_write_permitted,\s*safe_write_permitted,\s*u5_healthy\)') {
    throw 'Write permission projection must retain exact paired HEALTH/SNAPSHOT ownership and USB policy'
}
foreach ($name in @('cota_u5_staged_try_commit', 'cota_u5_trial_try_commit',
                    'cota_s3_activation_try_commit', 'cota_s3_stage_try_start',
                    'cota_s3_ready_try_commit')) {
    $body = Function-Body $main $name
    if ($body -notmatch 'cota_u5_health_facts\(' -or
        $body -notmatch '\.u5_safe\s*=\s*(?:health_facts_available\s*&&\s*)?u5_safe' -or
        $body -notmatch '\.stable_power\s*=\s*(?:health_facts_available\s*&&\s*)?stable_power') {
        throw "Exact U5 health facts are not bound at OTA phase gate: $name"
    }
}
$candidateFacts = Function-Body $main 'cota_install_candidate_verification_facts'
$u5VerifiedAssignment = '(?s)\*u5_verified\s*=\s*cota_admit_owner_ready\s*&&\s*companion_s3_cota_admit_owner_state\(&cota_admit_owner\)\s*==\s*COMPANION_S3_COTA_ADMIT_VERIFIED\s*&&\s*cota_admit_selection_matches\(&cota_admit_owner\.selection,\s*&cota_admit_selection\)'
if ($candidateFacts -notmatch 'cota_admission_revalidated' -or
    $candidateFacts -notmatch 'cota_read_service\.state != COMPANION_COTA_READ_READY' -or
    $candidateFacts -notmatch 'companion_cota_admission_matches\(&cota_admission, &joint_ota\)' -or
    $candidateFacts -notmatch 'cota_admission_binding_matches\(&admission, cota_admission_binding\)' -or
    $candidateFacts -notmatch '\*s3_verified\s*=\s*false;' -or
    $candidateFacts -notmatch '\*u5_verified\s*=\s*false;' -or
    $candidateFacts -notmatch $u5VerifiedAssignment -or
    $candidateFacts -match '\b(request|administrator|authorized)\b' -or
    $candidateFacts -notmatch 'cota_read_service\.transaction != admission\.transaction_id' -or
    $candidateFacts -notmatch 'cota_read_service\.package\.bytes != admission\.package\.bytes' -or
    $candidateFacts -notmatch 'memcmp\(cota_read_service\.package\.sha256, admission\.package\.sha256, 32U\) != 0' -or
    $candidateFacts -notmatch 'cota_admit_selection\.epoch != admission\.policy_epoch' -or
    $candidateFacts -notmatch 'cota_admit_selection\.transaction != admission\.transaction_id' -or
    $candidateFacts -notmatch 'trust\.policy_epoch != admission\.policy_epoch' -or
    $candidateFacts -notmatch 'image->bytes > admission\.package\.bytes - image->offset') {
    throw 'Candidate facts must default false, use local admission only, and bind U5 VERIFIED to its exact selection'
}
$targetGate = Function-Body $main 's3_ota_target_gate'
$deployment = Function-Body $main 's3_ota_target_read_facts'
if ($targetGate -notmatch '!deployment\.physical_binding_released' -or
    $targetGate -notmatch '!deployment\.secure_boot_facts_verified' -or
    $targetGate -notmatch '!deployment\.flash_encryption_facts_verified' -or
    $targetGate -notmatch 'cota_install_candidate_verification_facts\(&s3_verified,\s*&u5_verified\)' -or
    $targetGate -notmatch 'cota_u5_health_facts\(now_ms,\s*&stable_power,\s*&u5_safe,\s*&u5_healthy\)' -or
    $targetGate -notmatch 'cota_install_authorized\(' -or
    $deployment -notmatch 'companion_cota_deployment_read_facts\(facts\)') {
    throw 'Candidate verification must retain independent physical binding, release-security and device Flash gates'
}
$deploymentSource = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/cota_deployment.c') -Raw
if ($deploymentSource -notmatch 'esp_secure_boot_enabled\(\)' -or
    $deploymentSource -notmatch 'esp_flash_encryption_enabled\(\)' -or
    $deploymentSource -notmatch 'ESP_FLASH_ENC_MODE_RELEASE' -or
    $deploymentSource -notmatch 'esp_secure_boot_read_key_digests' -or
    $deploymentSource -notmatch 'companion_cota_deployment_witness' -or
    $deploymentSource -notmatch 'volatile_copy' -or
    $deploymentSource -match '\bnvs_(open|get_blob|set_blob|commit|flash_init|flash_generate_keys)\s*\(') {
    throw 'Deployment provider must retain actual native root/release-security and read-only protected witness authority'
}
$handler = Function-Body $http 'cota_request_handler'
$routeCapacity = [regex]::Matches($http, 'config\.max_uri_handlers\s*=\s*(\d+)U')
$registeredRoutes = [regex]::Matches($http, 'httpd_register_uri_handler\(server_context\.server,\s*&[A-Za-z0-9_]+\)')
$webhookRoutes = [regex]::Matches($http, 'httpd_register_uri_handler\(server_context\.server,\s*server_context\.wechat_[a-z_]+\)')
$cotaMethods = [regex]::Match($http, 'const httpd_method_t cota_methods\[\]\s*=\s*\{([^}]+)\}')
$methodCount = [regex]::Matches($cotaMethods.Groups[1].Value, '\bHTTP_[A-Z]+\b').Count
$requiredCapacity = $registeredRoutes.Count + $methodCount - 1 + $webhookRoutes.Count
if ($routeCapacity.Count -eq 0 -or $registeredRoutes.Count -eq 0 -or
    -not $cotaMethods.Success -or $methodCount -ne 4 -or $webhookRoutes.Count -ne 2 -or
    @($routeCapacity | Where-Object { [int]$_.Groups[1].Value -lt $requiredCapacity }).Count -gt 0) {
    throw 'HTTP capacity must cover every route, OTA method and optional WeChat webhook'
}
if ($handler -notmatch '(?s)authorization == COMPANION_S3_SESSION_CHECK_DENIED.*?"401 Unauthorized".*?authorization != COMPANION_S3_SESSION_CHECK_CURRENT.*?"503 Service Unavailable".*?COMPANION_S3_SESSION_CHECK_BUSY.*?"AUTHORIZATION_BUSY".*?if \(!submit\(' -or
    $handler -notmatch 'cota_current_administrator' -or $handler -notmatch 'request->content_len != 0U' -or
    $handler -notmatch 'companion_cota_file_id_parse' -or $handler -notmatch '!status\.received' -or
    $handler -notmatch 'installing \? server_context\.cota_install : server_context\.cota_select' -or
    $http -notmatch 'uri = "/api/v1/ota/install"') {
    throw 'Explicit administrator install route/header/file-completion/capacity wiring missing'
}
$enqueue = Function-Body $main 'cota_install_enqueue'
if ($enqueue -match '\b(companion_cota_admission|esp_ota_|nvs_|cota_session_owner_send)' -or
    $enqueue -notmatch 'xQueueSend\(cota_install_queue, &request, 0U\)' -or
    $main -notmatch 'cota_install_request_poll\(\(uint32_t\)\(esp_timer_get_time\(\) / 1000LL\)\)' -or
    $main -notmatch 'companion_s3_lan_http_server_bind_cota_installation\(cota_install_enqueue, NULL\)') {
    throw 'HTTP callback must only enqueue for the existing serialized main task'
}
$installSession = Function-Body $main 'cota_install_session_current'
if ($installSession -notmatch 'cota_session_owner\.authenticated' -or
    $installSession -notmatch '!cota_session_owner\.legacy_session' -or
    $installSession -notmatch 'companion_s3_cota_session_owner_get_session\(&cota_session_owner,\s*session\)' -or
    $installSession -notmatch 'memcmp\(session,\s*cota_read_service\.session') {
    throw 'Install authorization must survive same-session UART traffic but fail closed on session mismatch'
}
$installFacts = Function-Body $main 'cota_install_read_facts'
if ($installFacts -notmatch 'facts->session_established\s*=\s*cota_install_session_current\(\)' -or
    $installFacts -notmatch 'facts->administrator\s*=\s*companion_s3_lan_http_server_check_session\(administrator, true\)') {
    throw 'Exact active authenticated session identity is required for install authorization'
}
$installPoll = Function-Body $main 'cota_install_request_poll'
if ($installPoll -notmatch '(?s)xQueuePeek\(cota_install_queue, &request, 0U\).*?facts\.administrator == COMPANION_S3_SESSION_CHECK_BUSY.*?COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS\)\s*\{\s*return;\s*\}.*?xQueueReceive\(cota_install_queue, &request, 0U\).*?companion_s3_cota_install_bind') {
    throw 'Authorization contention must retain the exact queued request only within its original deadline'
}
$stagePoll = Function-Body $main 'cota_s3_stage_try_poll'
if ($stagePoll -notmatch 'COMPANION_S3_COTA_SESSION_WAIT_OPERATION' -or
    $stagePoll -notmatch 'COMPANION_S3_COTA_SESSION_RESPONSE_READY' -or
    $stagePoll -notmatch 'Let the UART owner finish its request' -or
    $stagePoll -notmatch 'return;') {
    throw 'S3 package verification must not revoke an in-flight UART owner at its SDK safety gate'
}
$restoreBinding = Function-Body $main 'cota_restore_installed_admission_binding'
if ($restoreBinding -notmatch 'cota_admission_revalidated' -or
    $restoreBinding -notmatch 'cota_u5_durable_state_matches_journal\(\)' -or
    $restoreBinding -notmatch 'COMPANION_JOINT_OTA_S3_TRIAL.*COMPANION_JOINT_OTA_REVERTED' -or
    $restoreBinding -notmatch 'COMPANION_JOINT_OTA_CONFIRM_RECOVERY' -or
    $restoreBinding -notmatch 'cota_admission_binding_digest\(&admission,\s*binding\)' -or
    $restoreBinding -match 'COMPANION_JOINT_OTA_VERIFIED|COMPANION_JOINT_OTA_WAIT_POWER') {
    throw 'Post-trial restart may restore only the exact revalidated admission digest after U5 journal reconciliation'
}
$lines.Add('PASS: owner-matched U5 power/safety phases; local+U5 candidate verification and independent physical/Flash gates retained')
$lines.Add('PASS: exact authenticated install session survives UART use; staging yields the request slot; post-trial restart rebind is journal-bound')
$lines.Add('PASS: select/install authorization contention returns busy before dispatch; queued install preserves its deadline')
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3/app'), '-I', (Join-Path $projectRoot 's3/target'),
    '-I', (Join-Path $projectRoot 'contracts'),
    (Join-Path $projectRoot 's3/tests/host/test_s3_cota_install_request.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_install_request.c'), '-o', $executable)
$lines.Add('RUN: clang C11 fixed-memory explicit install authorization owner')
foreach ($line in @(& $compiler @arguments 2>&1)) { $lines.Add([string]$line) }
$code = $LASTEXITCODE
if ($code -eq 0) {
    foreach ($line in @(& $executable 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
}
$lines.Add("EXIT: $code")
$lines | Set-Content -LiteralPath $LogPath -Encoding utf8
$lines | Write-Output
exit $code
