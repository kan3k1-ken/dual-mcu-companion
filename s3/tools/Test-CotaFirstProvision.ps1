[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-first-provision-20261003\focused.log'
}
$outputRoot = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$vendor = Join-Path $projectRoot 's3\components\cota_cbor\vendor'
$executable = Join-Path $outputRoot 'test_s3_cota_first_provision.exe'
$fixture = Join-Path $outputRoot 'first-provision-public-test-seed.bin'
$lines = [Collections.Generic.List[string]]::new()
function Invoke-Checked([string]$Command, [string[]]$Arguments) {
    $result = @(& $Command @Arguments 2>&1)
    foreach ($line in $result) { $lines.Add([string]$line); Write-Output $line }
    if ($LASTEXITCODE -ne 0) { throw "Failed: $Command exit=$LASTEXITCODE" }
}
try {
    $common = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-I', (Join-Path $projectRoot 's3\target'),
        '-I', (Join-Path $projectRoot 's3\app'),
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs\cota_first_provision'),
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs\cota_trial_runtime'),
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs'), '-I', $vendor)
    $arguments = $common + @('-DCBOR_PARSER_MAX_RECURSIONS=8',
        (Join-Path $projectRoot 's3\tests\host\test_s3_cota_first_provision.c'),
        (Join-Path $projectRoot 's3\target\cota_first_provision.c'),
        (Join-Path $projectRoot 's3\target\cota_trust.c'),
        (Join-Path $projectRoot 's3\target\cota_trust_nvs.c'),
        (Join-Path $projectRoot 's3\target\s3_cota_floor_nvs.c'),
        (Join-Path $projectRoot 's3\app\s3_cota_floor_journal.c')) +
        @('cborparser.c', 'cborparser_dup_string.c', 'cborvalidation.c', 'cborencoder.c',
          'cborencoder_close_container_checked.c' | ForEach-Object { Join-Path $vendor $_ }) +
        @('-lbcrypt', '-o', $executable)
    Invoke-Checked $compiler $arguments
    Invoke-Checked $executable @('seed', $fixture)
    foreach ($scenario in @('success', 'security', 'stack', 'mode', 'signature', 'dirty',
        'counter', 'trial', 'boot', 'keys', 'unencrypted', 'mount', 'read', 'readback',
        'lost-security') + @(0..13 | ForEach-Object { "conflict$_" }) +
        @(1..6 | ForEach-Object { "write$_"; "commit$_" }) +
        @(0..5 | ForEach-Object { "resume$_" }) + @('idempotent')) {
        Invoke-Checked $executable @($scenario, $fixture)
    }
    # Normal-mode object must not retain any hardware/NVS/crypto dependencies.
    $disabledObject = Join-Path $outputRoot 'first-provision-disabled.o'
    Invoke-Checked $compiler ($common + @('-DCOTA_FIRST_PROVISION_DISABLED_TEST', '-c',
        (Join-Path $projectRoot 's3\target\cota_first_provision.c'), '-o', $disabledObject))
    $symbolTool = (Get-Command llvm-nm -ErrorAction Stop).Source
    $undefined = @(& $symbolTool --undefined-only $disabledObject 2>&1)
    if ($LASTEXITCODE -ne 0 -or @($undefined | Where-Object { "$_".Trim() }).Count -ne 0) {
        throw "Normal-mode object contains external dependencies: $undefined"
    }
    $lines.Add('PASS: normal-mode object has no external SDK/NVS/crypto dependencies')

    $rootHeader = [IO.File]::ReadAllText((Join-Path $projectRoot 's3\target\cota_release_root.h'))
    $initializer = [regex]::Match($rootHeader, '(?s)public_key\[65\]\s*=\s*\{(.*?)\}').Groups[1].Value
    [byte[]]$publicBytes = @([regex]::Matches($initializer, '0x([0-9a-f]{2})') | ForEach-Object {
        [Convert]::ToByte($_.Groups[1].Value, 16)
    })
    $pin = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($publicBytes)).ToLowerInvariant()
    if ($publicBytes.Length -ne 65 -or $pin -ne 'defe082ba1c2f231bed3f2b66890f79134099fdec8fc0ad5e876fc9e27d7ee1c') {
        throw 'Compiled public maintenance root differs from the existing same-PC release root.'
    }
    $lines.Add("PASS: exact existing public release root pin=$pin")

    $configSource = Join-Path $projectRoot 's3\sdkconfig.telesky-esp32-s3'
    $configOverlay = Join-Path $projectRoot 's3\sdkconfig.cota-release.defaults'
    $configOutput = Join-Path $projectRoot ('s3\.pio\config\sdkconfig.cota-release-contract-' + [guid]::NewGuid().ToString('N'))
    $sourceHash = (Get-FileHash -LiteralPath $configSource -Algorithm SHA256).Hash
    $prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
    try {
        foreach ($maintenance in @($true, $false)) {
            $prepared = @(& $prepare -SourceConfig $configSource -Overlay $configOverlay -Output $configOutput -CotaImageCounter 2 -CotaFirstProvision:$maintenance)
            foreach ($line in $prepared) { $lines.Add([string]$line) }
            $expected = if ($maintenance) { 'CONFIG_COMPANION_COTA_FIRST_PROVISION=y' } else { '# CONFIG_COMPANION_COTA_FIRST_PROVISION is not set' }
            if (-not ([IO.File]::ReadAllLines($configOutput) -ccontains $expected)) { throw 'Explicit maintenance config routing failed.' }
        }
    }
    finally { if (Test-Path -LiteralPath $configOutput) { Remove-Item -LiteralPath $configOutput } }
    if ((Get-FileHash -LiteralPath $configSource -Algorithm SHA256).Hash -ne $sourceHash) { throw 'Development config was modified.' }
    $rejected = $false
    try { & (Join-Path $PSScriptRoot 'Invoke-Build.ps1') -CotaFirstProvision -LogPath (Join-Path $outputRoot 'invalid-profile.log') }
    catch { $rejected = $_.Exception.Message -match 'explicit release maintenance profile' }
    if (-not $rejected) { throw 'Development profile accepted first provisioning.' }
    $lines.Add('PASS: explicit maintenance opt-in, default-off reset and development rejection')
    $lines.Add('PASS: first provisioning host fault/restart/no-overwrite tests; physical deployment is unverified')
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
catch {
    $lines.Add("FAIL: $($_.Exception.Message)")
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
    throw
}
