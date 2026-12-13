[CmdletBinding()]
param(
    [string]$NormalBuildRoot,
    [string]$OtaBuildRoot
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$targetRoot = Join-Path $integrationRoot 'u5\target'
if ([string]::IsNullOrWhiteSpace($NormalBuildRoot)) {
    $NormalBuildRoot = Join-Path $targetRoot 'artifacts\build'
}
if ([string]::IsNullOrWhiteSpace($OtaBuildRoot)) {
    $OtaBuildRoot = Join-Path $targetRoot 'artifacts\ota-app-build'
}

$normalElf = Join-Path $NormalBuildRoot 'target.elf'
$otaElf = Join-Path $OtaBuildRoot 'target.elf'
$otaMap = Join-Path $OtaBuildRoot 'target.map'
$otaCache = Join-Path $OtaBuildRoot 'CMakeCache.txt'
$otaLinker = Join-Path $targetRoot 'STM32U575xx_OTA_APP.ld'
$objdump = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-objdump.exe' } else { (Get-Command arm-none-eabi-objdump -ErrorAction Stop).Source }

foreach ($path in @($normalElf, $otaElf, $otaMap, $otaCache, $otaLinker, $objdump)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "OTA application layout input is missing: $path"
    }
}
if ([IO.Path]::GetFullPath($normalElf) -eq [IO.Path]::GetFullPath($otaElf)) {
    throw 'Normal and OTA application builds must use distinct ELF paths.'
}

function Read-LoadLayout([string]$ElfPath) {
    $sections = & $objdump -h $ElfPath
    if ($LASTEXITCODE -ne 0) {
        throw "Unable to inspect ELF sections: $ElfPath"
    }

    $vectorAddress = $null
    [UInt64]$flashEnd = 0
    foreach ($line in $sections) {
        if ($line -match '^\s*\d+\s+(\S+)\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)\s+') {
            $name = $Matches[1]
            [UInt64]$size = [Convert]::ToUInt64($Matches[2], 16)
            [UInt64]$vma = [Convert]::ToUInt64($Matches[3], 16)
            [UInt64]$lma = [Convert]::ToUInt64($Matches[4], 16)
            if ($name -eq '.isr_vector') {
                $vectorAddress = $vma
            }
            if ($lma -ge 0x08000000 -and $lma -lt 0x08200000) {
                $end = $lma + $size
                if ($end -gt $flashEnd) {
                    $flashEnd = $end
                }
            }
        }
    }
    if ($null -eq $vectorAddress -or $flashEnd -eq 0) {
        throw "ELF has no inspectable vector/Flash layout: $ElfPath"
    }
    return [pscustomobject]@{ VectorAddress = $vectorAddress; FlashEnd = $flashEnd }
}

function Read-SymbolAddress([string]$ElfPath, [string]$Symbol) {
    $symbols = & $objdump -t $ElfPath
    if ($LASTEXITCODE -ne 0) {
        throw "Unable to inspect ELF symbols: $ElfPath"
    }
    foreach ($line in $symbols) {
        if ($line -match ('^([0-9A-Fa-f]{8})\s+.*\s' + [regex]::Escape($Symbol) + '$')) {
            return [Convert]::ToUInt64($Matches[1], 16)
        }
    }
    throw "ELF symbol is missing: $Symbol in $ElfPath"
}

$normal = Read-LoadLayout $normalElf
$ota = Read-LoadLayout $otaElf
if ($normal.VectorAddress -ne 0x08000000) {
    throw ('Normal build vector moved from 0x08000000 to 0x{0:X8}.' -f $normal.VectorAddress)
}
if ($ota.VectorAddress -ne 0x08020200) {
    throw ('OTA application vector must start after the 512-byte MCUboot header at 0x08020200, got 0x{0:X8}.' -f $ota.VectorAddress)
}
if ($ota.FlashEnd -gt 0x080F0000) {
    throw ('OTA application crosses the Secondary boundary: end=0x{0:X8}.' -f $ota.FlashEnd)
}
foreach ($elf in @($normalElf, $otaElf)) {
    $expectedSymbols = @{
        '__u5_profile_slot0_start' = 0x081D0000
        '__u5_profile_slot1_start' = 0x081D2000
        '__u5_profile_storage_end' = 0x081F0000
        '__u5_profile_legacy_slot0_start' = 0x081FC000
        '__u5_profile_legacy_slot1_start' = 0x081FE000
    }
    foreach ($item in $expectedSymbols.GetEnumerator()) {
        $actual = Read-SymbolAddress $elf $item.Key
        if ($actual -ne $item.Value) {
            throw ('ELF symbol {0} expected 0x{1:X8}, got 0x{2:X8}.' -f
                $item.Key, $item.Value, $actual)
        }
    }
}

$cache = Get-Content -Raw -LiteralPath $otaCache
if ($cache -notmatch '(?m)^COMPANION_LINKER_SCRIPT:FILEPATH=.*STM32U575xx_OTA_APP\.ld\s*$') {
    throw 'OTA build cache does not bind COMPANION_LINKER_SCRIPT to the OTA linker.'
}
$linker = Get-Content -Raw -LiteralPath $otaLinker
if ($linker -notmatch 'ROM\s*\(rx\)\s*:\s*ORIGIN\s*=\s*0x08020200\s*,\s*LENGTH\s*=\s*\(832K\s*-\s*0x200\)') {
    throw 'OTA linker does not reserve the fixed 512-byte MCUboot header inside Primary.'
}
if ($linker -notmatch 'ASSERT\s*\(\s*ORIGIN\(ROM\)\s*\+\s*LENGTH\(ROM\)\s*<=\s*0x080F0000') {
    throw 'OTA linker does not assert the Secondary-slot boundary.'
}

$systemSource = Get-Content -LiteralPath (Join-Path $targetRoot 'Core\Src\system_stm32u5xx.c') -Raw
if ($systemSource -notmatch '#ifndef\s+VECT_TAB_OFFSET[\s\S]*?#define\s+VECT_TAB_OFFSET\s+0x00000000UL[\s\S]*?#endif') {
    throw 'SystemInit does not preserve the normal vector default while allowing an OTA build override.'
}

$compileCommands = Get-Content -LiteralPath (Join-Path $otaBuildRoot 'compile_commands.json') -Raw
if ($compileCommands -notmatch 'VECT_TAB_OFFSET=0x00020200UL') {
    throw 'OTA application compilation does not select the Primary vector offset 0x00020200.'
}

[pscustomobject]@{
    status = 'pass'
    normalVector = ('0x{0:X8}' -f $normal.VectorAddress)
    otaVector = ('0x{0:X8}' -f $ota.VectorAddress)
    otaFlashEnd = ('0x{0:X8}' -f $ota.FlashEnd)
    secondaryStart = '0x080F0000'
    normalElf = [IO.Path]::GetFullPath($normalElf)
    otaElf = [IO.Path]::GetFullPath($otaElf)
}
