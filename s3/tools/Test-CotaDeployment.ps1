[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts/s3/cota-deployment-witness-20261003/focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$pioCore = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $env:USERPROFILE '.platformio' }
$vendor = if ($env:COMPANION_MBEDTLS_DIR) { $env:COMPANION_MBEDTLS_DIR } else { (Join-Path $pioCore 'packages/framework-espidf/components/mbedtls/mbedtls') -replace '\\', '/' }
$stubs = Join-Path $projectRoot 's3/tests/host/stubs/cota_deployment'
$lines = [Collections.Generic.List[string]]::new()
function Invoke-Checked([string]$Command, [string[]]$Arguments) {
    $result = @(& $Command @Arguments 2>&1)
    foreach ($line in $result) { $lines.Add([string]$line); Write-Output $line }
    if ($LASTEXITCODE -ne 0) { throw "Failed: $Command exit=$LASTEXITCODE" }
}
function Header-Array([string]$Name, [byte[]]$Bytes) {
    return "static const uint8_t ${Name}[$($Bytes.Length)] = {" +
        (($Bytes | ForEach-Object { '0x' + $_.ToString('x2') }) -join ',') + "};`n"
}
function Hash([byte[]]$Bytes) { return ,([Security.Cryptography.SHA256]::HashData($Bytes)) }
function Put32([byte[]]$Bytes, [int]$Offset, [uint32]$Value) {
    [BitConverter]::GetBytes($Value).CopyTo($Bytes, $Offset)
}
$curveOrder = [Numerics.BigInteger]::Parse('0FFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551', [Globalization.NumberStyles]::HexNumber)
function Write-Scalar([byte[]]$Bytes, [int]$Offset, [Numerics.BigInteger]$Value) {
    [byte[]]$encoded = $Value.ToByteArray($true, $true)
    [Array]::Clear($Bytes, $Offset, 32)
    $encoded.CopyTo($Bytes, $Offset + 32 - $encoded.Length)
}
function Sign-Record([byte[]]$Bytes, [switch]$WrongDomain) {
    [byte[]]$prefix = [Text.Encoding]::ASCII.GetBytes('COTA-DEPLOYMENT-V1')
    if (-not $WrongDomain) { $prefix = $prefix + [byte]0 }
    [byte[]]$inputBytes = $prefix + $Bytes[0..223]
    [byte[]]$signature = $testSigner.SignHash((Hash $inputBytes), [Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation)
    $scalar = [Numerics.BigInteger]::new([byte[]]$signature[32..63], $true, $true)
    if ($scalar -gt ($curveOrder / 2)) { Write-Scalar $signature 32 ($curveOrder - $scalar) }
    $signature.CopyTo($Bytes, 224)
    return ,$Bytes
}
$testSigner = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
$wrongSigner = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
try {
    $parameters = $testSigner.ExportParameters($false)
    [byte[]]$publicKey = @([byte]4) + $parameters.Q.X + $parameters.Q.Y
    $wrongParameters = $wrongSigner.ExportParameters($false)
    [byte[]]$wrongKey = @([byte]4) + $wrongParameters.Q.X + $wrongParameters.Q.Y
    [byte[]]$record = [byte[]]::new(288)
    [Text.Encoding]::ASCII.GetBytes('CDP1').CopyTo($record, 0)
    $record[4] = 1; $record[6] = 32; $record[7] = 1
    Put32 $record 8 1; Put32 $record 12 3
    ([byte[]](1..12)).CopyTo($record, 16)
    ([byte[]]@(2, 3, 4, 5, 6, 7)).CopyTo($record, 28)
    [Convert]::FromHexString('743cdf8363e0c7ce8c826d6ecc36d0760b588521544343b4a774235871aa2c70').CopyTo($record, 40)
    [Convert]::FromHexString('9d73bf0dd586ee848052810829d2d9a0383260b04df7c58b06525ebfb86800a7').CopyTo($record, 72)
    (Hash $publicKey).CopyTo($record, 104)
    $profile = 'COTA-BUS-V1;U5=STM32U575,USART3,PC10,PC11;S3=ESP32-S3,UART1,GPIO17,GPIO18;115200,460800;physical-trusted-fixed-assembly'
    (Hash ([Text.Encoding]::ASCII.GetBytes($profile))).CopyTo($record, 136)
    (Hash ([Text.Encoding]::ASCII.GetBytes('synthetic-desktop-evidence-not-hardware'))).CopyTo($record, 168)
    $record = Sign-Record $record
    [byte[]]$changed = $record.Clone(); $changed[168] = $changed[168] -bxor 1
    $changed = Sign-Record $changed
    $invalid = [Collections.Generic.List[byte[]]]::new()
    foreach ($offset in @(0, 4, 6, 7, 8, 12, 28, 34, 40, 72, 104, 136, 200, 223)) {
        [byte[]]$bad = $record.Clone(); $bad[$offset] = $bad[$offset] -bxor 1
        $invalid.Add((Sign-Record $bad))
    }
    foreach ($uidValue in @([byte]0, [byte]255)) {
        [byte[]]$bad = $record.Clone()
        for ($i = 16; $i -lt 28; $i++) { $bad[$i] = $uidValue }
        $invalid.Add((Sign-Record $bad))
    }
    [byte[]]$bad = $record.Clone(); [Array]::Clear($bad, 168, 32)
    $invalid.Add((Sign-Record $bad))
    $invalid.Add((Sign-Record ([byte[]]$record.Clone()) -WrongDomain))
    [byte[]]$bad = $record.Clone()
    $s = [Numerics.BigInteger]::new([byte[]]$record[256..287], $true, $true)
    Write-Scalar $bad 256 ($curveOrder - $s); $invalid.Add($bad)
    foreach ($scalarOffset in @(224, 256)) {
        foreach ($value in @([Numerics.BigInteger]::Zero, $curveOrder)) {
            [byte[]]$bad = $record.Clone(); Write-Scalar $bad $scalarOffset $value
            $invalid.Add($bad)
        }
    }
    $fixture = "#include <stdint.h>`n" + (Header-Array 'test_public_key' $publicKey) +
        (Header-Array 'wrong_public_key' $wrongKey) + (Header-Array 'valid_record' $record) +
        (Header-Array 'changed_record' $changed) + "static const uint8_t invalid_records[][288] = {`n"
    foreach ($bad in $invalid) { $fixture += '{' + (($bad | ForEach-Object { '0x' + $_.ToString('x2') }) -join ',') + "},`n" }
    $fixture += "};`n"
    [IO.File]::WriteAllText((Join-Path $outputRoot 'deployment-fixture.h'), $fixture, [Text.UTF8Encoding]::new($false))
    $testRootHeader = "#include <stdint.h>`n" + (Header-Array 'companion_cota_release_public_key' $publicKey)
    [IO.File]::WriteAllText((Join-Path $outputRoot 'cota_release_root.h'), $testRootHeader, [Text.UTF8Encoding]::new($false))
    $rootText = [IO.File]::ReadAllText((Join-Path $projectRoot 's3/target/cota_release_root.h'))
    $rootInitializer = [regex]::Match($rootText, '(?s)public_key\[65\]\s*=\s*\{(.*?)\}').Groups[1].Value
    [byte[]]$productionKey = @([regex]::Matches($rootInitializer, '0x([0-9a-f]{2})') | ForEach-Object { [Convert]::ToByte($_.Groups[1].Value, 16) })
    if ([Convert]::ToHexString((Hash $productionKey)).ToLowerInvariant() -ne 'defe082ba1c2f231bed3f2b66890f79134099fdec8fc0ad5e876fc9e27d7ee1c') { throw 'Production root pin changed.' }
    [IO.File]::WriteAllText((Join-Path $outputRoot 'production-public-key.h'), (Header-Array 'production_public_key' $productionKey), [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $outputRoot 'cota_deployment_witness.h'), "#include <stdint.h>`nextern uint8_t test_witness_records[2][288];`n#define companion_cota_deployment_witness test_witness_records`n", [Text.UTF8Encoding]::new($false))
    $provider = Join-Path $projectRoot 's3/target/cota_deployment.c'
    $providerCopy = Join-Path $outputRoot 'deployment-under-test.c'
    Copy-Item -LiteralPath $provider -Destination $providerCopy
    if ((Get-FileHash $provider).Hash -ne (Get-FileHash $providerCopy).Hash) { throw 'Provider test copy is not byte-identical.' }
    $lines.Add('SCOPE: byte-identical actual provider, SDK facts mocked, real pinned mbedTLS ES256/SHA; ephemeral synthetic test key, no release private key or hardware')
    $common = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-DMBEDTLS_CONFIG_FILE="cota_mbedtls_config.h"', '-I', $outputRoot, '-I', $stubs,
        '-I', (Join-Path $projectRoot 's3/tests/host/stubs/cota_first_provision'),
        '-I', (Join-Path $projectRoot 's3/tests/host/stubs/cota_trial_runtime'),
        '-I', (Join-Path $projectRoot 's3/target'), '-I', (Join-Path $projectRoot 's3/app'),
        '-I', (Join-Path $projectRoot 'contracts'), '-I', (Join-Path $vendor 'include'))
    $cryptoObject = Join-Path $outputRoot 'real-cota-crypto.o'
    Invoke-Checked $compiler ($common + @('-Dcompanion_cota_verify_es256=real_companion_cota_verify_es256', '-c',
        (Join-Path $projectRoot 's3/target/cota_crypto.c'), '-o', $cryptoObject))
    $objects = @($cryptoObject)
    foreach ($name in @('bignum', 'bignum_core', 'bignum_mod', 'bignum_mod_raw', 'ecp', 'ecp_curves',
        'ecdsa', 'sha256', 'platform', 'platform_util', 'constant_time', 'asn1parse', 'asn1write')) {
        $objectPath = Join-Path $outputRoot ($name + '.o')
        Invoke-Checked $compiler ($common + @('-Wno-error', '-c', (Join-Path $vendor ('library/' + $name + '.c')), '-o', $objectPath))
        $objects += $objectPath
    }
    $sources = @((Join-Path $projectRoot 's3/tests/host/test_s3_cota_deployment.c'),
        (Join-Path $projectRoot 's3/target/cota_deployment_record.c'))
    $executable = Join-Path $outputRoot 'test_s3_cota_deployment.exe'
    Invoke-Checked $compiler ($common + $sources + @($providerCopy) + $objects + @('-o', $executable))
    Invoke-Checked $executable @('crypto')
    foreach ($i in 0..22) { Invoke-Checked $executable @("native-roots-$i") }
    foreach ($i in 10..22) {
        Invoke-Checked $executable @("root-admission-$i")
        Invoke-Checked $executable @("root-live-$i")
    }
    $control = @(& $executable nominal 2>&1)
    foreach ($line in $control) { $lines.Add([string]$line); Write-Output $line }
    if ($LASTEXITCODE -ne 0) { throw 'Nominal deployment provider failed.' }
    $liveCallbacks = [int]([regex]::Match(($control -join "`n"), 'LIVE_CALLBACKS=(\d+)').Groups[1].Value)
    $initCallbacks = [int]([regex]::Match(($control -join "`n"), 'INIT_CALLBACKS=(\d+)').Groups[1].Value)
    if ($liveCallbacks -lt 20 -or $initCallbacks -lt $liveCallbacks) { throw 'Missing exact callback boundary controls.' }
    foreach ($i in 1..$liveCallbacks) { Invoke-Checked $executable @("revoke-$i") }
    foreach ($i in 1..$initCallbacks) { Invoke-Checked $executable @("init-revoke-$i") }
    foreach ($i in 0..17) { Invoke-Checked $executable @("failure-$i") }
    foreach ($i in 0..9) { Invoke-Checked $executable @("init-failure-$i") }
    $productionExe = Join-Path $outputRoot 'test_s3_cota_deployment_production_root.exe'
    Invoke-Checked $compiler ($common + $sources + @($provider) + $objects + @('-o', $productionExe))
    Invoke-Checked $productionExe @('production-bound')
    Invoke-Checked $productionExe @('production-wrong-identity')
    $disabledExe = Join-Path $outputRoot 'test_s3_cota_deployment_unencrypted.exe'
    Invoke-Checked $compiler ($common + @('-DCOTA_DEPLOYMENT_NO_ENCRYPTION_TEST') + $sources +
        @($provider) + $objects + @('-o', $disabledExe))
    Invoke-Checked $disabledExe @('disabled')
    $lines.Add("PASS: live $liveCallbacks + startup $initCallbacks revocation boundaries, 18 live/10 startup denials; no NVS blob/open/write/init/key-generation APIs linked; exactly one startup mapping/config read and no repeated ES256/maps in gates")
    $lines.Add('LIMIT: factory/security/NVS inputs are mocks; fixed-assembly commissioning and physical battery/actuator/paired acceptance remain unproven')
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
catch {
    $lines.Add("FAIL: $($_.Exception.Message)")
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
    throw
}
finally {
    if ($null -ne $testSigner) { $testSigner.Dispose() }
    if ($null -ne $wrongSigner) { $wrongSigner.Dispose() }
}
