[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$outputRoot = Join-Path $u5Root 'target\artifacts\host-tools'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null

$cases = @(
    @{ Name = 'image-transfer'; Sources = @(
        (Join-Path $u5Root 'tests\host\test_u5_cota_image_transfer.c'),
        (Join-Path $u5Root 'app\u5_cota_image_transfer.c')) },
    @{ Name = 'install-journal'; Sources = @(
        (Join-Path $u5Root 'tests\host\test_u5_cota_install_journal.c'),
        (Join-Path $u5Root 'app\u5_cota_image_transfer.c'),
        (Join-Path $u5Root 'app\u5_cota_install_journal.c')) },
    @{ Name = 'install-owner'; Sources = @(
        (Join-Path $u5Root 'tests\host\test_u5_cota_install_owner.c'),
        (Join-Path $u5Root 'app\u5_cota_image_transfer.c'),
        (Join-Path $u5Root 'app\u5_cota_install_journal.c'),
        (Join-Path $u5Root 'app\u5_cota_install_owner.c'),
        (Join-Path $u5Root 'app\u5_ota_staging.c'),
        (Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib\source\sha256.c'),
        (Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib\source\utils.c')) },
    @{ Name = 'boot-image'; Sources = @(
        (Join-Path $u5Root 'tests\host\test_u5_cota_boot_image.c'),
        (Join-Path $u5Root 'target\u5_cota_boot_image.c')) }
)

foreach ($case in $cases) {
    $output = Join-Path $outputRoot ('test_u5_cota_' + $case.Name + '.exe')
    $arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-I', (Join-Path $u5Root 'app'),
        '-I', (Join-Path $u5Root 'target'),
        '-I', (Join-Path $u5Root 'bootloader\include'),
        '-I', (Join-Path $u5Root 'third_party\mcuboot-2.4.0\boot\bootutil\include'),
        '-I', (Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib\include')) +
        @($case.Sources) + @('-o', $output)
    & $compiler @arguments
    if ($LASTEXITCODE -ne 0) { throw "U5 COTA $($case.Name) host build failed." }
    & $output
    if ($LASTEXITCODE -ne 0) { throw "U5 COTA $($case.Name) host test failed." }
}
& (Join-Path $PSScriptRoot 'Test-CotaPairedRollback.ps1')
if ($LASTEXITCODE -ne 0) { throw 'U5 paired rollback host checks failed.' }
