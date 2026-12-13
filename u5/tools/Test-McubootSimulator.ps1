[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$SourcePath,
    [string]$OutputPath = ''
)

$ErrorActionPreference = 'Stop'
$expectedMcuboot = '6d3b3d2c38ab20c242e5b9abb04d050086383eb2'
$expectedMbedTls = '2ca6c285a0dd3f33982dd57299012dacab1ff206'
$expectedFramework = '750634d3a51eb9d61b59fd5d801546927c946588'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$provenancePath = Join-Path $integrationRoot 'u5\third_party\mcuboot-2.4.0\COMPANION_PROVENANCE.json'
$provenance = Get-Content -LiteralPath $provenancePath -Raw | ConvertFrom-Json
if ($provenance.commit -ne $expectedMcuboot) { throw 'Frozen MCUboot provenance does not match simulator contract.' }

$source = [IO.Path]::GetFullPath($SourcePath)
if ($source -notmatch '^([A-Za-z]):\\(.*)$') {
    throw "Simulator source must be an absolute Windows drive path: $source"
}
$drive = $Matches[1].ToLowerInvariant()
$tail = $Matches[2].Replace('\', '/')
if ($tail.Contains("'")) { throw 'Simulator source path cannot contain a single quote.' }
$wslSource = "/mnt/$drive/$tail"
$features = 'sig-ecdsa,validate-primary-slot,max-align-16,hw-rollback-protection'
$script = @'
set -euo pipefail
cd '__SOURCE__'
test "$(git rev-parse HEAD)" = '__MCUBOOT__'
test "$(git -C ext/mbedtls rev-parse HEAD)" = '__MBEDTLS__'
test "$(git -C ext/mbedtls/framework rev-parse HEAD)" = '__FRAMEWORK__'
test -f sim/Cargo.toml
cd sim
source "$HOME/.cargo/env"
printf 'MCUBOOT_COMMIT=%s\n' "$(git -C .. rev-parse HEAD)"
printf 'MBEDTLS_COMMIT=%s\n' "$(git -C ../ext/mbedtls rev-parse HEAD)"
printf 'MBEDTLS_FRAMEWORK_COMMIT=%s\n' "$(git -C ../ext/mbedtls/framework rev-parse HEAD)"
printf 'FEATURES=__FEATURES__\n'
cargo test --release --features '__FEATURES__' -- --list
cargo test --release --features '__FEATURES__' -- --nocapture
'@
$script = $script.Replace('__SOURCE__', $wslSource).
    Replace('__MCUBOOT__', $expectedMcuboot).
    Replace('__MBEDTLS__', $expectedMbedTls).
    Replace('__FRAMEWORK__', $expectedFramework).
    Replace('__FEATURES__', $features)
$encodedScript = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($script))
$runner = "echo '$encodedScript' | base64 -d | bash"

if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $OutputPath = Join-Path $integrationRoot "artifacts\u5\simulation\mcuboot-official-$stamp.log"
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutputPath) | Out-Null
$output = & wsl.exe -d Ubuntu -- bash -lc $runner 2>&1
$exitCode = $LASTEXITCODE
$output | Set-Content -LiteralPath $OutputPath -Encoding utf8
if ($exitCode -ne 0) { throw "MCUboot simulator failed with exit code $exitCode. See $OutputPath" }
$text = $output -join "`n"
if ($text -notmatch '25 passed; 0 failed') {
    throw "Simulator output did not prove the required 25-test core campaign. See $OutputPath"
}
$requiredTests = @(
    'bad_secondary_slot', 'basic_revert', 'revert_with_fails', 'perm_with_fails',
    'perm_with_random_fails', 'status_write_fails_complete', 'status_write_fails_with_reset',
    'downgrade_prevention', 'hw_prot_missing_security_cnt', 'hw_prot_failed_security_cnt_check'
)
foreach ($test in $requiredTests) {
    if ($text -notmatch "(?m)^$([regex]::Escape($test)): test\s*$" -or
        $text -notmatch "(?m)^test $([regex]::Escape($test)) (has been running for over 60 seconds\r?\n)?test $([regex]::Escape($test)) \.\.\. ok\s*$" -and
        $text -notmatch "(?m)^test $([regex]::Escape($test)) \.\.\. ok\s*$") {
        throw "Simulator output did not prove required test execution: $test. See $OutputPath"
    }
}
$buildOutputs = Get-ChildItem -LiteralPath (Join-Path $source 'target\release\build') `
    -Filter output -Recurse -File | Where-Object { $_.FullName -match 'mcuboot-sys-' }
$buildText = ($buildOutputs | ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw }) -join "`n"
if ($buildText -notmatch 'CONFIG_BOOT_SWAP_USING_SCRATCH' -or
    $buildText -notmatch 'MCUBOOT_SWAP_USING_SCRATCH' -or
    $buildText -match '\-DMCUBOOT_(OVERWRITE_ONLY|SWAP_USING_MOVE|SWAP_USING_OFFSET)') {
    throw 'Simulator compiler evidence does not prove the exclusive scratch-swap configuration.'
}
Write-Output "MCUboot official scratch-swap simulator: PASS (25/25); evidence=$OutputPath"
