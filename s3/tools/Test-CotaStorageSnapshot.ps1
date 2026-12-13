[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$board = Join-Path $root 's3'
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $root 'artifacts/s3/cota-current-storage-snapshot-20261005/focused.log' }
$output = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$lines = [Collections.Generic.List[string]]::new()
function Checked([string]$Command, [string[]]$Arguments) {
    # Native clang diagnostics are emitted on stderr.  With PowerShell's global
    # Stop preference, a diagnostic line can terminate this helper before the
    # complete compiler output and exit code are captured.  Keep the preference
    # local while invoking the native command so failures remain actionable.
    $preference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $result = @(& $Command @Arguments 2>&1)
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $preference
    }
    foreach ($line in $result) { $lines.Add([string]$line); Write-Output $line }
    if ($exitCode -ne 0) { throw "Command failed: $Command exit=$exitCode" }
}
$config = Join-Path $board ('.pio/config/sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
try {
    $cc = (Get-Command clang -ErrorAction Stop).Source
    $nm = (Get-Command llvm-nm -ErrorAction Stop).Source
    $pioCore = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $env:USERPROFILE '.platformio' }
    $sdk = if ($env:COMPANION_MBEDTLS_DIR) { $env:COMPANION_MBEDTLS_DIR } else { (Join-Path $pioCore 'packages/framework-espidf/components/mbedtls/mbedtls') -replace '\\', '/' }
    $stub = Join-Path $board 'tests/host/stubs/cota_storage_snapshot'
    $includes = @('-I', $stub, '-I', (Join-Path $board 'target'), '-I', (Join-Path $sdk 'include'), '-I', (Join-Path $sdk 'library'), '-DMBEDTLS_CONFIG_FILE="snapshot_crypto_config.h"')
    # Compile original SDK sources without ESP target accelerators; no vendor edits.
    $crypto = @('aes', 'gcm', 'cipher', 'cipher_wrap', 'block_cipher', 'bignum', 'bignum_core', 'bignum_mod', 'bignum_mod_raw', 'ecdh', 'ecp', 'ecp_curves', 'ecp_curves_new', 'md', 'sha256', 'hkdf', 'constant_time', 'platform', 'platform_util', 'base64')
    $objects = @()
    foreach ($name in $crypto) {
        $object = Join-Path $output ($name + '.o')
        Checked $cc (@('-std=c11', '-O2') + $includes + @('-c', (Join-Path $sdk "library/$name.c"), '-o', $object))
        $objects += $object
    }
    $common = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror') + $includes
    $exe = Join-Path $output 'storage-snapshot.exe'
    $wire = Join-Path $output 'synthetic-ciphertext.serial'
    Checked $cc ($common + @((Join-Path $board 'tests/host/test_s3_cota_storage_snapshot.c')) + $objects + @('-lbcrypt', '-o', $exe))
    Checked $exe @($wire)
    $source = Join-Path $board 'target/cota_storage_snapshot.c'
    $object = Join-Path $output 'snapshot.o'
    Checked $cc ($common + @('-c', $source, '-o', $object))
    $symbols = @(& $nm --undefined-only $object 2>&1)
    if ($LASTEXITCODE -ne 0 -or ($symbols -join "`n") -match '(esp_flash_(write|erase|set)|esp_efuse_.*(write|burn)|nvs_(open|set|commit)|printf|log_write)') { throw 'Snapshot has mutation/plaintext log dependencies.' }
    Checked $cc ($common + @('-Os', '-DCOTA_SNAPSHOT_TEST_DISABLED', '-c', $source, '-o', $object))
    $symbols = @(& $nm --undefined-only $object 2>&1)
    if ($LASTEXITCODE -ne 0 -or @($symbols | Where-Object { ([string]$_).Trim() }).Count -ne 0) { throw 'Disabled normal snapshot has SDK dependencies.' }
    $bad = @(& $cc @common -DCOTA_SNAPSHOT_TEST_UNSAFE -c $source -o $object 2>&1)
    if ($LASTEXITCODE -eq 0 -or ($bad -join "`n") -notmatch 'snapshot requires') { throw 'Snapshot accepted non-maintenance configuration.' }
    $prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
    $point = '046b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c2964fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5'
    $args = @{ SourceConfig = (Join-Path $board 'sdkconfig.telesky-esp32-s3'); Overlay = (Join-Path $board 'sdkconfig.cota-release.defaults'); Output = $config; CotaImageCounter = 2 }
    & $prepare @args -CotaNvsPreserve -CotaStorageWitness -CotaStorageSnapshot -CotaSnapshotRecipient $point | Out-Null
    $text = [IO.File]::ReadAllText($config)
    if ($text -notmatch '(?m)^CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT=y\r?$' -or -not $text.Contains('CONFIG_COMPANION_COTA_SNAPSHOT_RECIPIENT="' + $point + '"')) { throw 'Explicit encrypted snapshot binding lost.' }
    foreach ($native in @($false, $true)) {
        & $prepare @args -CotaNativeSecurity:$native | Out-Null
        $text = [IO.File]::ReadAllText($config)
        if ($text -notmatch '(?m)^# CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT is not set\r?$' -or $text.Contains($point)) { throw 'Snapshot/recipient leaked into normal/native config.' }
    }
    foreach ($selection in @(@{ CotaStorageSnapshot = $true }, @{ CotaSnapshotRecipient = $point }, @{ CotaStorageSnapshot = $true; CotaNvsPreserve = $true; CotaStorageWitness = $true; CotaSnapshotRecipient = '04bad' })) {
        $rejected = $false
        try { & $prepare @args @selection | Out-Null } catch { $rejected = $true }
        if (-not $rejected) { throw 'Unsafe snapshot config accepted.' }
    }
    $python = if ($env:COMPANION_PYTHON) { $env:COMPANION_PYTHON } else { (Get-Command python -ErrorAction Stop).Source }
    $protectedTest = Join-Path $output ('protected-test-' + [Guid]::NewGuid().ToString('N'))
    Checked $python @('-B', (Join-Path $board 'tests/host/test_s3_cota_storage_snapshot.py'), '--sdk-wire', $wire, '--output-root', $protectedTest)
    foreach ($script in @($PSCommandPath, $prepare, (Join-Path $PSScriptRoot 'Invoke-Build.ps1'), (Join-Path $PSScriptRoot 'Test-CotaNvsPreserve.ps1'), (Join-Path $root '.codex/workspaces/s3/Read-CotaStorageSnapshot.ps1'))) {
        $tokens = $null; $errors = $null
        $null = [Management.Automation.Language.Parser]::ParseFile($script, [ref]$tokens, [ref]$errors)
        if ($errors.Count -gt 0) { throw "PowerShell parse errors: $script" }
    }
    $lines.Add('PASS: real SDK crypto/host interoperability, confidentiality, read-only, fault/transport refusal, normal/native isolation, DPAPI readback and PS AST')
} catch {
    $lines.Add("FAIL: $($_.Exception.Message)")
    throw
} finally {
    if (Test-Path -LiteralPath $config) { Remove-Item -LiteralPath $config }
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
$global:LASTEXITCODE = 0
