[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$outputRoot = Join-Path $u5Root 'target/artifacts/host-tools'
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$executable = Join-Path $outputRoot 'test_u5_cota_install_effect_gates.exe'
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $u5Root 'app'), '-I', (Join-Path $u5Root 'bootloader/include'),
    '-I', (Join-Path $u5Root 'third_party/mcuboot-2.4.0/ext/tinycrypt/lib/include'))
$sources = @('tests/host/test_u5_cota_install_effect_gates.c', 'app/u5_cota_image_transfer.c',
    'app/u5_cota_install_journal.c', 'app/u5_cota_install_owner.c', 'app/u5_ota_staging.c',
    'third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/sha256.c',
    'third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/utils.c')
$output = @(& $compiler @arguments @($sources | ForEach-Object { Join-Path $u5Root $_ }) -o $executable 2>&1)
$code = $LASTEXITCODE
if ($code -eq 0) { $output += @(& $executable 2>&1); $code = $LASTEXITCODE }
if ($LogPath) { $output | Set-Content -LiteralPath $LogPath -Encoding utf8 }
$output | Write-Output
if ($code -ne 0) { throw "U5 COTA install effect gates failed: $code" }
$source = [IO.File]::ReadAllText((Join-Path $u5Root 'target/u5_cota_install_target.c'))
$native = [Collections.Generic.List[string]]::new()
$enum = [regex]::Match($source, '(?ms)^enum \{.*?^\};')
if (-not $enum.Success) { throw 'Native target constants are missing' }
$native.Add($enum.Value)
foreach ($name in @('native_effect_allowed', 'flash_range', 'erase_pages', 'program')) {
    $match = [regex]::Match($source, '(?ms)^static bool ' + $name + '\([^;{]*\)\s*\{.*?^\}')
    if (-not $match.Success) { throw "Native target function is missing: $name" }
    $native.Add($match.Value)
}
$include = Join-Path $outputRoot 'cota-native-effects.inc'
$native -join "`n`n" | Set-Content -LiteralPath $include -Encoding utf8
$nativeExe = Join-Path $outputRoot 'test_u5_cota_install_native_effects.exe'
$nativeOutput = @(& $compiler @arguments '-I' $outputRoot '-DWIN32_LEAN_AND_MEAN' '-DNOMINMAX' `
    (Join-Path $u5Root 'tests/host/test_u5_cota_install_native_effects.c') -o $nativeExe 2>&1)
$code = $LASTEXITCODE
if ($code -eq 0) { $nativeOutput += @(& $nativeExe 2>&1); $code = $LASTEXITCODE }
if ($LogPath) { $nativeOutput | Add-Content -LiteralPath $LogPath -Encoding utf8 }
$nativeOutput | Write-Output
if ($code -ne 0) { throw "U5 native Flash effect gates failed: $code" }
