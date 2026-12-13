[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-trusted-first-selection-20260928\focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_first_selection.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3\app'),
    '-I', (Join-Path $projectRoot 's3\target'),
    '-I', (Join-Path $projectRoot 's3\tests\host\stubs'),
    (Join-Path $projectRoot 's3\tests\host\test_s3_cota_first_selection.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_first_selection.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_snapshot.c'),
    '-o', $executable
)
$compileOutput = @(& $compiler @arguments 2>&1)
$code = $LASTEXITCODE
$lines = @('RUN: clang C11 S3 COTA first source policy') + $compileOutput
if ($code -eq 0) {
    $lines += @(& $executable 2>&1)
    $code = $LASTEXITCODE
}
if ($code -eq 0) {
    $packageExecutable = Join-Path $outputRoot 'test_s3_cota_package_verifier.exe'
    $vendor = Join-Path $projectRoot 's3\components\cota_cbor\vendor'
    $packageArguments = @(
        '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-DCBOR_PARSER_MAX_RECURSIONS=8',
        '-I', (Join-Path $projectRoot 's3\app'),
        '-I', (Join-Path $projectRoot 's3\target'),
        '-I', (Join-Path $projectRoot 'contracts'),
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs'),
        '-I', $vendor,
        (Join-Path $projectRoot 's3\tests\host\test_s3_cota_package_verifier.c'),
        (Join-Path $projectRoot 's3\target\cota_package.c'),
        (Join-Path $vendor 'cborparser.c'),
        (Join-Path $vendor 'cborparser_dup_string.c'),
        (Join-Path $vendor 'cborvalidation.c'),
        (Join-Path $vendor 'cborencoder.c'),
        (Join-Path $vendor 'cborencoder_close_container_checked.c'),
        '-o', $packageExecutable
    )
    $lines += 'RUN: clang C11 S3 bounded COTA verifier'
    $lines += @(& $compiler @packageArguments 2>&1)
    $code = $LASTEXITCODE
    if ($code -eq 0) {
        $lines += @(& $packageExecutable 2>&1)
        $code = $LASTEXITCODE
    }
}
if ($code -eq 0) {
    $seedExecutable = Join-Path $outputRoot 'test_s3_cota_successor_seed.exe'
    $targetMain = Get-Content -Raw (Join-Path $projectRoot 's3\target\main.c')
    $bootRecord = [regex]::Match($targetMain, '(?ms)^static bool cota_successor_boot_record\([^;{]*\)\s*\{.*?^\}')
    $rollback = [regex]::Match($targetMain, '(?ms)^static bool cota_successor_boot_begin_rollback\([^;{]*\)\s*\{.*?^\}')
    if (-not $bootRecord.Success -or -not $rollback.Success) { throw 'Could not extract live successor boot persistence.' }
    Set-Content -Encoding ascii (Join-Path $outputRoot 'successor-boot-record.inc') @($bootRecord.Value, $rollback.Value)
    $seedArguments = @(
        '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-I', $outputRoot,
        '-I', (Join-Path $projectRoot 's3\app'),
        '-I', (Join-Path $projectRoot 's3\target'),
        '-I', (Join-Path $projectRoot 'contracts'),
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs\cota_trial_runtime'),
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs'),
        (Join-Path $projectRoot 's3\tests\host\test_s3_cota_successor_seed.c'),
        (Join-Path $projectRoot 's3\target\joint_ota_nvs.c'),
        (Join-Path $projectRoot 's3\target\s3_cota_candidate_boot_nvs.c'),
        (Join-Path $projectRoot 's3\app\s3_cota_candidate_boot_journal.c'),
        (Join-Path $projectRoot 's3\app\joint_ota_coordinator.c'),
        (Join-Path $projectRoot 's3\app\joint_ota_journal.c'),
        '-o', $seedExecutable
    )
    $lines += 'RUN: clang C11 actual successor coordinator NVS adapter with reset/commit fixtures'
    $lines += @(& $compiler @seedArguments 2>&1)
    $code = $LASTEXITCODE
    if ($code -eq 0) {
        $lines += @(& $seedExecutable 2>&1)
        $code = $LASTEXITCODE
    }
}
if ($code -eq 0) {
    $target = Get-Content -Raw -LiteralPath (Join-Path $projectRoot 's3/target/main.c')
    $bindings = [regex]::Match($target, '(?ms)^        const bool first = cota_first_floor_read\(NULL\);.*?^    }')
    if (-not $bindings.Success -or $bindings.Value -notmatch
        '(?s)const bool successor = cota_successor_selection_available\(\);.*?if \(first \|\| successor\) \{[^}]*bind_cota_selection\(' -or
        $bindings.Value -notmatch '(?s)if \(first \|\| successor\) \{.*?bind_cota_selection\(.*?\r?\n            }\s*cota_install_queue =.*?bind_cota_installation\(' -or
        $bindings.Value -notmatch '(?s)if \(first && COMPANION_COTA_USB_BOARD_ONLY\) \{[^}]*bind_cota_trust\(') {
        throw 'Eligible terminal boot must reach successor selection and install without binding first-only Trust.'
    }
    $preflight = [regex]::Match($target, '(?ms)^static void cota_successor_preflight_poll\([^;{]*\)\s*\{.*?^\}')
    $refresh = [regex]::Match($target, '(?ms)^static bool cota_successor_refresh\([^;{]*\)\s*\{.*?^\}')
    $snapshotPoll = [regex]::Match($target, '(?ms)^static void cota_u5_snapshot_try_poll\([^;{]*\)\s*\{.*?^\}')
    $selection = [regex]::Match($target, '(?ms)^static void cota_first_selection_poll\([^;{]*\)\s*\{.*?^\}')
    if (-not $preflight.Success -or -not $refresh.Success -or -not $snapshotPoll.Success -or -not $selection.Success -or
        $preflight.Value -match '\b(?:companion_cota_admission_select_commit|companion_cota_read_service_select)\s*\(' -or
        $refresh.Value -notmatch '(?s)terminal_attempts\s*>=\s*COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS\)\s*\{.*?if \(!cota_successor_checked\) \{[^}]*cota_successor_trial_predecessor = true;[^}]*\} else \{\s*cota_first_selection_cancel\(' -or
        $snapshotPoll.Value -notmatch '(?s)if \(cota_successor_trial_predecessor && peer_error != 4U &&[^}]*COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR\) \{\s*cota_first_selection_cancel\(' -or
        $selection.Value -notmatch '(?s)cota_first_started_ms\) > 120000U\)\s*\{\s*cota_first_selection_cancel\(') {
        throw 'Successor preflight must stay read-only, with initial-only fallback and a bounded SELECT lifetime.'
    }
    $rxStart = $target.IndexOf('while (cota_session_owner_ready) {', $target.IndexOf('companion_s3_lan_http_server_service_mood_history();'))
    if ($rxStart -lt 0) { throw 'Missing COTA runtime receive dispatch.' }
    $rxEnd = $target.IndexOf('const bool pair_exclusive', $rxStart)
    if ($rxEnd -lt 0) { throw 'Missing COTA receive-loop end.' }
    $dispatch = $target.Substring($rxStart, $rxEnd - $rxStart)
    if ($dispatch -notmatch '(?s)cota_successor_transfer_authority\(.*?CHECK_BUSY\)\s*\{\s*break;.*?cota_first_selection_cancel\(.*?companion_s3_u5_uart_backend_take_cota\(.*?companion_s3_cota_session_owner_receive\(' -or
        $dispatch -notmatch '(?s)if \(cota_successor_transfer_active\)\s*\{\s*\(void\)companion_cota_read_service_poll\(&cota_successor_read_service,.*?\}\s*else\s*\{\s*\(void\)companion_cota_read_service_poll\(&cota_read_service,' -or
        $target -notmatch '(?s)if \(cota_session_owner_ready && !cota_trust_active && !pair_exclusive &&\s*!cota_successor_transfer_active\)\s*\{[^}]*companion_cota_read_service_poll\(&cota_read_service,' -or
        $target -notmatch 'cota_successor_transfer_active\s+\|\|\s+companion_s3_cota_admit_owner_active') {
        throw 'Successor reads must check authority before dequeue/replay and own the fast read loop exclusively.'
    }
    $lines += 'PASS: target successor selection/install routes, first-only Trust, initial-only trial fallback and selection deadline'
    $lines += 'PASS: successor grant keeps BUSY frames queued, gates replay and excludes ordinary read dispatch'
    $transfer = [regex]::Match($target, '(?ms)^static void cota_successor_transfer_poll\([^;{]*\)\s*\{.*?^\}')
    if (-not $transfer.Success -or
        $transfer.Value -notmatch '(?s)!companion_joint_ota_nvs_probe_successor\(&candidate,\s*&exists\).*?cota_first_selection_cancel\("successor coordinator probe rejected"\);\s*return;.*?cota_successor_prepare_read_only = exists;.*?cota_successor_prepare_local\(exists\).*?exists \? COMPANION_COTA_SUCCESSOR_PREPARE_RECHECK\s*:\s*COMPANION_COTA_SUCCESSOR_PREPARE.*?cota_successor_transfer_authority\(.*?CHECK_CURRENT\s*\|\|\s*!companion_s3_cota_session_owner_request\(.*?cota_successor_prepare_pending = true;' -or
        $target -notmatch '(?s)retry_authority\s*=\s*\(cota_successor_prepare_pending\s*\|\|\s*cota_successor_health_active\)\s*\?\s*cota_successor_transfer_authority\(cota_poll_ms\).*?retry_authority == COMPANION_S3_SESSION_CHECK_DENIED.*?cota_first_selection_cancel\(.*?retry_authority != COMPANION_S3_SESSION_CHECK_CURRENT\s*\|\|\s*companion_s3_cota_session_owner_poll\(') {
        throw 'Successor preparation send and retry must require current administrator authority.'
    }
    $lines += 'PASS: successor preparation writes locally before send and DENIED/BUSY cannot retransmit'
    if ($transfer.Value -notmatch '(?s)cota_successor_prepare_pending\)\s*\{.*?COMPANION_COTA_SUCCESSOR_PREPARED.*?cota_successor_prepare_digest.*?cota_successor_seed_joint\(\)' -or
        $transfer.Value -match 'companion_s3_ota_target_(?:stage|activate)' -or
        $target -notmatch '(?s)static companion_joint_ota_successor_seed_t cota_successor_seed_joint\(void\).*?memcmp\(expected, stored, sizeof\(expected\)\).*?companion_joint_ota_nvs_seed_successor\(\s*&cota_successor_joint_nvs,\s*&cota_successor_joint,\s*&candidate,\s*cota_successor_prepare_read_only,') {
        throw 'Only authenticated exact peer readback and the exact stored preparation may seed the separate successor coordinator.'
    }
    $lines += 'PASS: successor restore requires exact dual preparations; SELECT has no staging/activation call'
    if ($transfer.Value -notmatch '(?s)cota_successor_seed_joint\(\).*?cota_successor_prepare_pending = false;\s*cota_successor_health_active = true;' -or
        $target -notmatch '(?s)static companion_s3_cota_u5_health_expected_t cota_successor_health_expected\(.*?preparation_sha256.*?static companion_s3_ota_target_gate_t cota_successor_peer_gate\(.*?companion_s3_cota_u5_health_owner_fresh\(.*?companion_s3_cota_u5_health_write_permissions\(.*?power\s*&&\s*safe\s*&&\s*healthy') {
        throw 'Live successor health must follow exact preparation and use full write permissions.'
    }
    $stage = [regex]::Match($target, '(?ms)^static void cota_successor_staging_poll\([^;{]*\)\s*\{.*?^\}')
    $activate = [regex]::Match($target, '(?ms)^static void cota_successor_activation_poll\([^;{]*\)\s*\{.*?^\}')
    if (-not $stage.Success -or
        $stage.Value -notmatch '(?s)!cota_install_authorized\(now_ms\).*?cota_successor_write_gate\(NULL, false\).*?companion_s3_cota_install_event\(&cota_successor_joint,.*?companion_joint_ota_step\(&cota_successor_joint,.*?companion_s3_ota_target_stage_begin_successor\(\s*&cota_successor_staging,\s*&cota_successor_joint,.*?package->sha256,.*?companion_s3_ota_target_stage_step\(&cota_successor_staging, &cota_successor_joint\)' -or
        $stage.Value -notmatch '(?s)COMPANION_JOINT_OTA_S3_TRIAL\)\s*\{\s*cota_successor_activation_poll\(\).*?COMPANION_JOINT_OTA_WAIT_POWER &&\s*cota_successor_staging\.state == COMPANION_S3_OTA_TARGET_READY\)\s*\{\s*cota_successor_power_ready\(\)' -or
        $target -notmatch '(?s)static companion_s3_ota_target_gate_t cota_successor_write_gate\([^;{]*\)\s*\{.*?activating\s*\?.*?COMPANION_JOINT_OTA_S3_TRIAL.*?!cota_install_authorized\(.*?return cota_successor_peer_gate\(' -or
        $activate.Value -notmatch '(?s)cota_successor_write_gate\(NULL, true\).*?companion_s3_ota_target_activate\(&cota_successor_staging,\s*&cota_successor_joint\).*?ESP_OTA_IMG_NEW.*?cota_successor_write_gate\(NULL, true\).*?esp_restart\(') {
        throw 'Live successor staging must use exact authorized WAIT_POWER, current health and the separate inactive partition writer.'
    }
    $lines += 'PASS: successor staging, durable POWER_READY and native slot selection use exact INSTALL and health'
    $recovery = [regex]::Match($target, '(?ms)^static void cota_successor_boot_poll\([^;{]*\)\s*\{.*?^\}')
    if (-not $recovery.Success -or
        $target -notmatch '(?s)cota_restore_installed_admission_binding\(\);\s*\(void\)companion_cota_read_service_poll\([^;]+;\s*if \(!atomic_load\(&cota_first_busy\)\)\s*\{\s*cota_successor_boot_poll\(\);' -or
        $recovery.Value -notmatch '(?s)companion_joint_ota_nvs_read_successor_trial\(.*?companion_cota_successor_package_verifier_begin\(.*?companion_cota_package_verifier_step\(.*?if \(!cota_successor_boot\.package_verified\).*?companion_s3_successor_boot_preparation_matches\(.*?companion_joint_ota_nvs_read_successor_trial\(.*?trial\.generation == cota_successor_boot\.trial\.generation.*?cota_successor_boot_measure\(&measured_boots\).*?state == COMPANION_S3_SUCCESSOR_BOOT_PENDING.*?paired = trial\.record\.stage == COMPANION_JOINT_OTA_HEALTH \|\|\s*trial\.record\.stage == COMPANION_JOINT_OTA_CONFIRM;.*?recorded = paired \|\| cota_successor_boot_record\(measured_boots\);.*?cota_successor_boot_health_bind\(raw \+ COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET\);.*?companion_s3_successor_boot_source_settled\(state\).*?recorded = trial\.record\.stage == COMPANION_JOINT_OTA_ROLLBACK \|\|\s*cota_successor_boot_begin_rollback\(measured_boots\);' -or
        $recovery.Value -match 'esp_restart|esp_ota_set_boot_partition|companion_joint_ota_step|cota_install_authorized') {
        throw 'The live successor boot check must revalidate the signed package and journal before measuring trial state.'
    }
    $record = [regex]::Match($target, '(?ms)^static bool cota_successor_boot_record\([^;{]*\)\s*\{.*?^\}')
    if (-not $record.Success -or
        $record.Value -notmatch '(?s)companion_joint_ota_nvs_restore_successor_trial\(.*?companion_s3_cota_candidate_boot_nvs_open_guarded\(.*?companion_s3_cota_candidate_boot_nvs_record\(.*?companion_s3_successor_boot_event\(.*?companion_joint_ota_step\(' -or
        $record.Value -match 'esp_restart|esp_ota_set_boot_partition|cota_install_authorized|acknowledge') {
        throw 'Successor coordinator boot count must follow its independently persisted native observation.'
    }
    $lines += 'PASS: signed V2, exact pending native boot and measured boot journal precede coordinator recovery'
}
if ($code -eq 0) {
    $extract = @'
from pathlib import Path
import sys
main, owner, output = (Path(p) for p in sys.argv[1:])
s = main.read_text(encoding='utf-8-sig')
start = s.index('static void cota_first_selection_poll(void) {')
body = s[start:s.index('\n}', start)+2]
log = body.index('ESP_LOGI(TAG, "COTA first package verification started')
left = body.index('\n    }\n', log)+len('\n    }\n')
right = body.index('\n    if (cota_admission.selection_checking)', left)
guard = body[left:right]
def function(source, signature):
    start=source.index(signature)
    return source[start:source.index('\n}',start)+2]
arbitration = function(s, 'static bool cota_idle_probe_allowed(')
successor = '\n\n'.join(function(s, signature) for signature in (
    'static bool cota_successor_install_request_is_new(',
    'static bool cota_successor_first_health_expired(',
))
deadline = next(line for line in s.splitlines()
                if line.startswith('#define COTA_SUCCESSOR_FIRST_HEALTH_TIMEOUT_MS '))
probe_call = s.rindex('if (companion_s3_cota_probe_poll(')
probe = s[probe_call:s.index('COMPANION_S3_COTA_PROBE_VERIFIED', probe_call)]
assert 'cota_idle_probe_allowed(' in probe and 'cota_successor_transfer_active' in probe
s = owner.read_text(encoding='utf-8-sig')
text='\n\n'.join(function(s, x) for x in ('static bool nonzero(', 'companion_s3_cota_session_state_t\ncompanion_s3_cota_session_owner_state(', 'bool companion_s3_cota_session_owner_get_session('))
text += '\n\n' + arbitration + '\n\n' + deadline + '\n' + successor
text+='\n\nstatic void production_selection_session_guard(void) {\n'+guard+'\n    ++advanced;\n}\n'
output.write_text(text,encoding='utf-8')
'@
    $guardInclude = Join-Path $outputRoot 'selection-session.inc'
    $lines += 'RUN: extracted production first-selection guard and actual session getters'
    $venvPython = Join-Path (Split-Path (Split-Path $projectRoot -Parent) -Parent) '.venv/Scripts/python.exe'
    $pythonExe = if ($env:COMPANION_PYTHON) { $env:COMPANION_PYTHON } elseif (Test-Path -LiteralPath $venvPython -PathType Leaf) { $venvPython } else { (Get-Command python -ErrorAction Stop).Source }
    $lines += @(& $pythonExe -B -c $extract (Join-Path $projectRoot 's3/target/main.c') (Join-Path $projectRoot 's3/app/s3_cota_session_owner.c') $guardInclude 2>&1)
    $code = $LASTEXITCODE
    if ($code -eq 0) {
        $guardExecutable = Join-Path $outputRoot 'test_s3_cota_selection_session.exe'
        $lines += @(& $compiler '-std=c11' '-Wall' '-Wextra' '-Wpedantic' '-Werror' '-I' (Join-Path $projectRoot 's3/app') '-I' $outputRoot (Join-Path $projectRoot 's3/tests/host/test_s3_cota_selection_session.c') '-o' $guardExecutable 2>&1)
        $code = $LASTEXITCODE
        if ($code -eq 0) {
            $lines += @(& $guardExecutable 2>&1)
            $code = $LASTEXITCODE
        }
    }
}
$lines += "EXIT: $code"
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
$lines | Write-Output
exit $code
