[CmdletBinding()]
param(
    [string]$LogPath,
    [string]$SignedFixture,
    [switch]$CompareInstallReceiver,
    [ValidatePattern('^[0-9a-f]{64}$')][string]$ExpectedSignedSha256
)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts/s3/cota-signed-partition-identity-20261001/focused.log'
}
if ([string]::IsNullOrWhiteSpace($SignedFixture) -ne [string]::IsNullOrWhiteSpace($ExpectedSignedSha256)) {
    throw 'Both exact signed fixture path and SHA-256 are required for a real-image regression.'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$lines = [Collections.Generic.List[string]]::new()
$targetSource = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/main.c') -Raw
$consumers = @(
    @{ Name = 'cota_confirmed_partition_source_snapshot'; Call = 'partition,\s*0U,\s*image_hash,\s*NULL' },
    @{ Name = 'cota_decision_target_facts'; Call = 'running,\s*0U,\s*facts->s3_image_sha256,\s*NULL' },
    @{ Name = 'cota_s3_confirm_try_mark_valid'; Call = 'running,\s*admission\.manifest\.images\[1\]\.bytes,\s*image_hash,\s*NULL' },
    @{ Name = 'cota_pair_finalization_read_facts'; Call = 'running,\s*admission->manifest\.images\[1\]\.bytes,\s*image_hash,\s*NULL' },
    @{ Name = 'cota_snapshot_produce'; Call = 'running,\s*0U,\s*image_hash,\s*&image_bytes' },
    @{ Name = 'cota_trial_partition_matches'; Call = 'partition,\s*candidate\s*\?\s*image->bytes\s*:\s*0U,\s*hash,\s*NULL' },
    @{ Name = 'cota_successor_boot_measure'; Call = 'candidate,\s*image->bytes,\s*hash,\s*NULL' }
)
if ($targetSource -match '\besp_partition_get_sha256\s*\(' -or
    [regex]::Matches($targetSource, '\bcompanion_s3_cota_partition_identity\s*\(').Count -ne $consumers.Count) {
    throw 'All COTA target consumers, including trial reset/rollback, must use canonical signed-image identity, never the SDK app digest.'
}
foreach ($consumer in $consumers) {
    $function = [regex]::Match($targetSource,
        '(?ms)^static (?:bool|void|companion_s3_successor_boot_state_t)\s+' + $consumer.Name + '\s*\([^;{]*\)\s*\{(?<body>.*?)^\}')
    if (-not $function.Success -or $function.Groups['body'].Value -notmatch
        ('\bcompanion_s3_cota_partition_identity\s*\(\s*' + $consumer.Call + '\s*\)')) {
        throw "Canonical identity/length binding missing from target consumer: $($consumer.Name)"
    }
}
foreach ($source in @(
    @{ Name = 'cota_first_local_source_snapshot'; Floor = '\bfloor\b' },
    @{ Name = 'cota_successor_capture'; Floor = 'floor\.record\.floor' }
)) {
    $function = [regex]::Match($targetSource,
        '(?ms)^static bool\s+' + $source.Name + '\s*\([^;{]*\)\s*\{(?<body>.*?)^\}')
    if (-not $function.Success -or $function.Groups['body'].Value -notmatch
        ('\bcota_confirmed_local_source_snapshot\s*\(\s*&?trust,\s*' + $source.Floor + '\s*,')) {
        throw "Protected-floor source path must use canonical signed-image identity: $($source.Name)"
    }
}
if ($targetSource -notmatch 'if\s*\(!source_running\s*&&\s*\(image_bytes\s*!=\s*admission\.manifest\.images\[1\]\.bytes\s*\|\|' -or
    (Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/CMakeLists.txt') -Raw) -notmatch '/cota_partition_identity\.c"') {
    throw 'Candidate SNAPSHOT must bind the admitted length and the target build must include the adapter.'
}
$lines.Add('PASS: all runtime consumers use native exact signed-image scope; source discovery/candidate length bindings present')
$startup = $targetSource.Substring($targetSource.IndexOf('void app_main(void) {'))
$prime = $startup.IndexOf('companion_s3_cota_measure_running_image()')
if ($prime -lt 0 -or $prime -gt $startup.IndexOf('companion_s3_cota_session_owner_init(') -or
    $targetSource -notmatch '(?s)const esp_err_t marked = esp_ota_mark_app_valid_cancel_rollback\(\);.{1,360}!companion_s3_cota_measure_running_image\(\)') {
    throw 'Running-slot measurement must precede UART requests and be renewed at native confirmation readback.'
}
$code = 0
foreach ($mode in @('release', 'development', 'signature-verifier-disabled')) {
    $executable = Join-Path $outputRoot "test_s3_cota_partition_identity-$mode.exe"
    $arguments = @(
        '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-DWIN32_LEAN_AND_MEAN',
        '-I', (Join-Path $projectRoot 's3/tests/host/stubs/cota_partition_identity'),
        '-I', (Join-Path $projectRoot 's3/tests/host/stubs'),
        '-I', (Join-Path $projectRoot 's3/target'),
        (Join-Path $projectRoot 's3/tests/host/test_s3_cota_partition_identity.c'),
        (Join-Path $projectRoot 's3/target/cota_partition_identity.c'),
        '-lbcrypt', '-o', $executable
    )
    if ($mode -eq 'development') { $arguments += '-DCOMPANION_COTA_IDENTITY_DEV_TEST' }
    if ($mode -eq 'signature-verifier-disabled') { $arguments += '-DCOMPANION_COTA_IDENTITY_NO_VERIFY_TEST' }
    $lines.Add("RUN: clang C11 $mode native-extent fault regression with real Windows SHA-256")
    foreach ($line in @(& $compiler @arguments 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
    if ($code -ne 0) { break }
    $testArguments = @()
    if ($mode -eq 'release' -and -not [string]::IsNullOrWhiteSpace($SignedFixture)) {
        $testArguments = @([IO.Path]::GetFullPath($SignedFixture), $ExpectedSignedSha256)
        $lines.Add('SCOPE: actual signed fixture byte/SHA regression; native device verifier and security facts are mocked, not HIL')
    }
    foreach ($line in @(& $executable @testArguments 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
    if ($code -ne 0) { break }
}
if ($code -eq 0) {
    . (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
    $crypto = @(Get-CotaHostCryptoArguments)
    $replayArgs = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-I', "$projectRoot/s3/tests/host/stubs/cota_partition_identity",
        '-I', "$projectRoot/s3/target", '-I', "$projectRoot/s3/app", '-I', "$projectRoot/contracts",
        "$projectRoot/s3/tests/host/test_s3_cota_install_poll.c", "$projectRoot/contracts/uart_protocol.c",
        "$projectRoot/s3/app/s3_u5_uart_multiplexer.c", "$projectRoot/s3/app/s3_cota_session_owner.c",
        "$projectRoot/s3/app/s3_cota_link.c", "$projectRoot/s3/app/s3_cota_snapshot.c")
    $exe = Join-Path $outputRoot 'test_s3_cota_install_poll.exe'
    if ($CompareInstallReceiver) {
        $old = git -C "$projectRoot/s3" show '14827e29df694d7bd4eca6448b5a6d73dfcc5b2a:target/cota_partition_identity.c'
        if ($LASTEXITCODE -ne 0) { throw 'Cannot read the installed receiver source' }
        $old | & $compiler @replayArgs -DCOMPANION_COTA_PRE_REPAIR_REPLAY -x c - -x none @crypto -o $exe
        if ($LASTEXITCODE -ne 0) { throw 'Old receiver replay did not build' }
        $lines.Add("Installed receiver: $(& $exe)")
        if ($LASTEXITCODE -ne 0) { throw 'Old receiver did not reproduce the timeout' }
    }
    & $compiler @replayArgs "$projectRoot/s3/target/cota_partition_identity.c" @crypto -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Repaired receiver replay did not build' }
    $lines.Add("Repaired receiver: $(& $exe)")
    $code = $LASTEXITCODE
}
$lines.Add("EXIT: $code")
$lines | Set-Content -LiteralPath $LogPath -Encoding utf8
$lines | Write-Output
exit $code
