[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$board = Join-Path $root 's3'
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $root 'artifacts/s3/cota-storage-witness-20261005/focused.log' }
$output = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$lines = [Collections.Generic.List[string]]::new()
function Checked([string]$Command, [string[]]$Arguments) {
    $result = @(& $Command @Arguments 2>&1)
    foreach ($line in $result) { $lines.Add([string]$line); Write-Output $line }
    if ($LASTEXITCODE -ne 0) { throw "Command failed: $Command exit=$LASTEXITCODE" }
}
$config = Join-Path $board ('.pio/config/sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
try {
    $cc = (Get-Command clang -ErrorAction Stop).Source
    $nm = (Get-Command llvm-nm -ErrorAction Stop).Source
    $common = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-I', (Join-Path $board 'target'))
    $stub = Join-Path $board 'tests/host/stubs/cota_storage_witness'
    $exe = Join-Path $output 'storage-witness.exe'
    Checked $cc ($common + @('-I', $stub, (Join-Path $board 'tests/host/test_s3_cota_storage_witness.c'), '-lbcrypt', '-o', $exe))
    Checked $exe @()
    $keyStub = Join-Path $board 'tests/host/stubs/cota_nvs_preserve'
    $exe = Join-Path $output 'storage-keys.exe'
    Checked $cc ($common + @('-I', $keyStub, '-DCONFIG_COMPANION_COTA_STORAGE_WITNESS=1', (Join-Path $board 'tests/host/test_s3_cota_storage_keys.c'), '-lbcrypt', '-o', $exe))
    Checked $exe @()
    foreach ($source in @('cota_storage_witness', 'cota_nvs_preserve')) {
        $selectedStub = if ($source -eq 'cota_storage_witness') { $stub } else { $keyStub }
        $object = Join-Path $output ($source + '.o')
        Checked $cc ($common + @('-I', $selectedStub, '-DCONFIG_COMPANION_COTA_STORAGE_WITNESS=1', '-c', (Join-Path $board "target/$source.c"), '-o', $object))
        $symbols = @(& $nm --undefined-only $object 2>&1)
        if ($LASTEXITCODE -ne 0 -or ($symbols -join "`n") -match '(write|erase|burn|generate|nvs_open|nvs_set|nvs_commit|printf|log_write)') { throw 'Read-only object contains mutation/log dependencies.' }
    }
    $source = Join-Path $board 'target/cota_storage_witness.c'
    Checked $cc ($common + @('-I', $stub, '-Os', '-DCOTA_STORAGE_TEST_DISABLED', '-c', $source, '-o', $object))
    $symbols = @(& $nm --undefined-only $object 2>&1)
    if ($LASTEXITCODE -ne 0 -or @($symbols | Where-Object { ([string]$_).Trim() }).Count -ne 0) { throw 'Normal disabled witness retains SDK dependencies.' }
    $bad = @(& $cc @common -I $stub -DCOTA_STORAGE_TEST_UNSAFE -c $source -o $object 2>&1)
    if ($LASTEXITCODE -eq 0 -or ($bad -join "`n") -notmatch 'Storage witness requires') { throw 'Witness accepted non-maintenance configuration.' }
    $prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
    $args = @{ SourceConfig = (Join-Path $board 'sdkconfig.telesky-esp32-s3'); Overlay = (Join-Path $board 'sdkconfig.cota-release.defaults'); Output = $config; CotaImageCounter = 2 }
    & $prepare @args -CotaNvsPreserve -CotaStorageWitness | Out-Null
    if ([IO.File]::ReadAllText($config) -notmatch '(?m)^CONFIG_COMPANION_COTA_STORAGE_WITNESS=y\r?$') { throw 'Explicit witness selection lost.' }
    foreach ($native in @($false, $true)) {
        & $prepare @args -CotaNativeSecurity:$native | Out-Null
        if ([IO.File]::ReadAllText($config) -notmatch '(?m)^# CONFIG_COMPANION_COTA_STORAGE_WITNESS is not set\r?$') { throw 'Witness leaked into normal/native release.' }
    }
    $rejected = $false
    try { & $prepare @args -CotaStorageWitness | Out-Null } catch { $rejected = $true }
    if (-not $rejected) { throw 'Witness accepted without maintenance selection.' }
    foreach ($script in @($PSCommandPath, $prepare, (Join-Path $PSScriptRoot 'Invoke-Build.ps1'), (Join-Path $PSScriptRoot 'Test-CotaNvsPreserve.ps1'))) {
        $tokens = $null; $errors = $null
        $null = [Management.Automation.Language.Parser]::ParseFile($script, [ref]$tokens, [ref]$errors)
        if ($errors.Count -gt 0) { throw "PowerShell parse errors: $script" }
    }
    $lines.Add('PASS: read-only object dependencies, disabled normal mode, explicit maintenance selection and normal/native isolation; PS AST passed')
} catch {
    $lines.Add("FAIL: $($_.Exception.Message)")
    throw
} finally {
    if (Test-Path -LiteralPath $config) { Remove-Item -LiteralPath $config }
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
$global:LASTEXITCODE = 0
