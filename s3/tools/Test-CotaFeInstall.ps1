[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$board = Join-Path $root 's3'
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $root 'artifacts/s3/cota-host-fe-install-20261005/focused.log' }
$output = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$lines = [Collections.Generic.List[string]]::new()
function Checked([string]$Command, [string[]]$Arguments) {
    $result = @(& $Command @Arguments 2>&1)
    foreach ($line in $result) { $lines.Add([string]$line); Write-Output $line }
    if ($LASTEXITCODE -ne 0) { throw "Command failed: $Command exit=$LASTEXITCODE" }
}
function Rejected([scriptblock]$Action, [string]$Name) {
    $rejected = $false
    try { & $Action | Out-Null } catch { $rejected = $true }
    if (-not $rejected) { throw "Unsafe FE installation profile accepted: $Name" }
}
$config = Join-Path $board ('.pio/config/sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
try {
    $cc = (Get-Command clang -ErrorAction Stop).Source
    $nm = (Get-Command llvm-nm -ErrorAction Stop).Source
    $pioCore = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $env:USERPROFILE '.platformio' }
    $sdk = if ($env:COMPANION_MBEDTLS_DIR) { $env:COMPANION_MBEDTLS_DIR } else { (Join-Path $pioCore 'packages/framework-espidf/components/mbedtls/mbedtls') -replace '\\', '/' }
    $stub = Join-Path $board 'tests/host/stubs/cota_fe_install'
    $snapshotStub = Join-Path $board 'tests/host/stubs/cota_storage_snapshot'
    $includes = @('-I', $stub, '-I', $snapshotStub, '-I', (Join-Path $board 'target'),
        '-I', (Join-Path $sdk 'include'), '-I', (Join-Path $sdk 'library'), '-DMBEDTLS_CONFIG_FILE="snapshot_crypto_config.h"')
    $crypto = @('aes', 'gcm', 'cipher', 'cipher_wrap', 'block_cipher', 'bignum', 'bignum_core', 'bignum_mod', 'bignum_mod_raw',
        'ecdh', 'ecp', 'ecp_curves', 'ecp_curves_new', 'md', 'sha256', 'hkdf', 'constant_time', 'platform', 'platform_util', 'base64')
    $objects = @()
    foreach ($name in $crypto) {
        $object = Join-Path $output ($name + '.o')
        Checked $cc (@('-std=c11', '-O2') + $includes + @('-c', (Join-Path $sdk "library/$name.c"), '-o', $object))
        $objects += $object
    }
    $common = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror') + $includes
    $harness = Join-Path $board 'tests/host/test_s3_cota_fe_install.c'
    $exe = Join-Path $output 'fe-install.exe'
    $badRecipient = Join-Path $output 'fe-install-bad-recipient.exe'
    $badBinding = Join-Path $output 'fe-install-bad-binding.exe'
    Checked $cc ($common + @($harness) + $objects + @('-lbcrypt', '-o', $exe))
    Checked $cc ($common + @('-DCONFIG_COMPANION_COTA_FE_INSTALL_RECIPIENT="04bad"', $harness) + $objects + @('-lbcrypt', '-o', $badRecipient))
    Checked $cc ($common + @('-DCONFIG_COMPANION_COTA_FE_INSTALL_BINDING="bad"', $harness) + $objects + @('-lbcrypt', '-o', $badBinding))
    $source = Join-Path $board 'target/cota_fe_install.c'
    $object = Join-Path $output 'fe-install.o'
    Checked $cc ($common + @('-c', $source, '-o', $object))
    $symbols = @(& $nm --undefined-only $object 2>&1)
    $writers = @($symbols | ForEach-Object { ([string]$_).Trim().Split(' ')[-1] } | Where-Object {
        $_ -notin @('esp_efuse_get_key_dis_write', 'esp_efuse_get_keypurpose_dis_write') -and
        $_ -match '(esp_efuse_.*(write|burn|enable|disable|set|batch)|esp_flash_(write|erase|set)|esp_partition_(write|erase)|nvs_(open|set|commit|erase)|esp_ota_|printf|log_write)'
    })
    if ($LASTEXITCODE -ne 0 -or $writers.Count -ne 1 -or $writers[0] -ne 'esp_efuse_write_key') { throw 'Installer mutation boundary differs from one official SDK key write.' }
    Checked $cc ($common + @('-Os', '-DCOTA_FE_TEST_DISABLED', '-c', $source, '-o', $object))
    $symbols = @(& $nm --undefined-only $object 2>&1)
    if ($LASTEXITCODE -ne 0 -or @($symbols | Where-Object { ([string]$_).Trim() }).Count -ne 0) { throw 'Disabled normal installer has SDK dependencies.' }
    $unsafe = @('CONFIG_COMPANION_COTA_STORAGE_WITNESS=0', 'CONFIG_COMPANION_COTA_NVS_PRESERVE=0',
        'CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT=1', 'CONFIG_SECURE_FLASH_ENC_ENABLED=1', 'CONFIG_SECURE_BOOT=1', 'CONFIG_EFUSE_VIRTUAL=1',
        'CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC=0', 'CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=1')
    foreach ($flag in $unsafe) {
        $bad = @(& $cc @common ("-D" + $flag) -c $source -o $object 2>&1)
        if ($LASTEXITCODE -eq 0 -or ($bad -join "`n") -notmatch 'FE key installation requires') { throw "Installer unsafe compile profile accepted: $flag" }
    }
    $point = '046b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c2964fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5'
    $binding = 'a5' * 32
    $prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
    $builder = Join-Path $PSScriptRoot 'Invoke-Build.ps1'
    $inputs = @((Join-Path $board 'sdkconfig.telesky-esp32-s3'), (Join-Path $board 'sdkconfig.cota-release.defaults'))
    $hashes = @($inputs | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash })
    $args = @{ SourceConfig = $inputs[0]; Overlay = $inputs[1]; Output = $config; CotaImageCounter = 2 }
    $selected = @{ CotaNvsPreserve = $true; CotaStorageWitness = $true; CotaFeKeyInstall = $true; CotaFeInstallRecipient = $point; CotaFeInstallBinding = $binding }
    & $prepare @args @selected | Out-Null
    $text = [IO.File]::ReadAllText($config)
    if ($text -notmatch '(?m)^CONFIG_COMPANION_COTA_FE_KEY_INSTALL=y\r?$' -or
        -not $text.Contains('CONFIG_COMPANION_COTA_FE_INSTALL_RECIPIENT="' + $point + '"') -or
        -not $text.Contains('CONFIG_COMPANION_COTA_FE_INSTALL_BINDING="' + $binding + '"') -or
        $text -notmatch '(?m)^CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC=y\r?$' -or
        $text -notmatch '(?m)^# CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC is not set\r?$') { throw 'Explicit installer public binding/internal DRAM isolation lost.' }
    $hash = (Get-FileHash -LiteralPath $config -Algorithm SHA256).Hash
    & $prepare @args @selected | Out-Null
    if ((Get-FileHash -LiteralPath $config -Algorithm SHA256).Hash -ne $hash) { throw 'Installer config is nondeterministic.' }
    foreach ($selection in @(@{}, @{ CotaNativeSecurity = $true }, @{ CotaNvsPreserve = $true; CotaStorageWitness = $true })) {
        & $prepare @args @selection | Out-Null
        $text = [IO.File]::ReadAllText($config)
        if ($text -notmatch '(?m)^# CONFIG_COMPANION_COTA_FE_KEY_INSTALL is not set\r?$' -or $text.Contains($point) -or $text.Contains($binding)) { throw 'Installer/recipient/binding leaked into another profile.' }
        if ($text -notmatch '(?m)^CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y\r?$') { throw 'Installer internal-memory override leaked into normal/native config.' }
    }
    $badSelections = @(@{ CotaFeKeyInstall = $true }, @{ CotaFeInstallRecipient = $point }, @{ CotaFeInstallBinding = $binding })
    foreach ($change in @(@{ CotaStorageSnapshot = $true; CotaSnapshotRecipient = $point }, @{ CotaNvsPreserve = $false },
        @{ CotaStorageWitness = $false }, @{ CotaFeInstallRecipient = '04bad' }, @{ CotaFeInstallRecipient = $point.ToUpperInvariant() },
        @{ CotaFeInstallBinding = 'bad' }, @{ CotaNativeSecurity = $true }, @{ CotaFirstProvision = $true })) {
        $bad = $selected.Clone()
        foreach ($name in $change.Keys) { $bad[$name] = $change[$name] }
        $badSelections += $bad
    }
    foreach ($selection in $badSelections) {
        Rejected { & $prepare @args @selection } 'prepare options'
        Rejected { & $builder -Environment telesky-esp32-s3-v1-release @selection } 'public build options'
    }
    Rejected { & $builder @selected } 'development profile'
    $python = if ($env:COMPANION_PYTHON) { $env:COMPANION_PYTHON } else { (Get-Command python -ErrorAction Stop).Source }
    Checked $python @('-B', (Join-Path $board 'tests/host/test_s3_cota_fe_install.py'), '--executable', $exe,
        '--bad-recipient', $badRecipient, '--bad-binding', $badBinding)
    foreach ($script in @($PSCommandPath, $prepare, $builder, (Join-Path $PSScriptRoot 'Test-CotaNvsPreserve.ps1'), (Join-Path $PSScriptRoot 'Invoke-HostTests.ps1'))) {
        $tokens = $null; $errors = $null
        $null = [Management.Automation.Language.Parser]::ParseFile($script, [ref]$tokens, [ref]$errors)
        if ($errors.Count -gt 0) { throw "PowerShell parse errors: $script" }
    }
    for ($i = 0; $i -lt $inputs.Count; ++$i) {
        if ((Get-FileHash -LiteralPath $inputs[$i] -Algorithm SHA256).Hash -ne $hashes[$i]) { throw 'Original config/overlay changed.' }
    }
    $lines.Add("PASS: one official key-write dependency, disabled zero dependencies, $($unsafe.Count) rejected compile profiles, deterministic exclusive config/public option exclusions, unchanged inputs and PS AST")
} catch {
    $lines.Add("FAIL: $($_.Exception.Message)")
    throw
} finally {
    if (Test-Path -LiteralPath $config) { Remove-Item -LiteralPath $config }
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
$global:LASTEXITCODE = 0
