[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $integrationRoot 'u5'
$provenancePath = Join-Path $u5Root 'third_party\mcuboot-2.4.0\COMPANION_PROVENANCE.json'
$provenance = Get-Content -LiteralPath $provenancePath -Raw | ConvertFrom-Json
if ($provenance.tag -ne 'v2.4.0' -or
    $provenance.commit -ne '6d3b3d2c38ab20c242e5b9abb04d050086383eb2' -or
    $provenance.archiveSha256 -ne 'e45751e9e7c75aa924a30f9261e1bc6f601bc04c5270b9f6fb456c303d68ea0b') {
    throw 'MCUboot provenance does not match the frozen upstream release.'
}

$readelf = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-readelf.exe' } else { (Get-Command arm-none-eabi-readelf -ErrorAction Stop).Source }
$nm = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-nm.exe' } else { (Get-Command arm-none-eabi-nm -ErrorAction Stop).Source }
foreach ($path in @(
    'boot\bootutil\src\loader.c', 'boot\bootutil\include\bootutil\image.h',
    'ext\tinycrypt\LICENSE', 'scripts\imgtool.py', 'LICENSE', 'NOTICE'
)) {
    if (-not (Test-Path -LiteralPath (Join-Path $u5Root "third_party\mcuboot-2.4.0\$path") -PathType Leaf)) {
        throw "Frozen MCUboot source is incomplete: $path"
    }
}

$tools = & (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1')
$python = $tools.Python
$env:PYTHONPATH = $tools.PythonPath
$imgtool = Join-Path $u5Root 'third_party\mcuboot-2.4.0\scripts\imgtool.py'
$temporaryRoot = Join-Path $env:TEMP ('companion-u5-imgtool-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporaryRoot | Out-Null
$key = Join-Path $temporaryRoot 'test-ec-p256.pem'
$image = Join-Path $temporaryRoot 'signed-upgrade.bin'
try {
    & $python -3 $imgtool keygen --key $key --type ecdsa-p256
    if ($LASTEXITCODE -ne 0) {
        throw 'Unable to generate the ephemeral MCUboot contract-test key.'
    }
    & (Join-Path $PSScriptRoot 'Invoke-McubootBuild.ps1') -SigningKeyPath $key
    $bootElf = Join-Path $u5Root 'target\artifacts\mcuboot-build\companion_u5_bootloader.elf'
    if (-not (Test-Path -LiteralPath $bootElf -PathType Leaf)) {
        throw "MCUboot ELF is missing: $bootElf"
    }
    $sections = & $readelf -SW $bootElf
    if ($LASTEXITCODE -ne 0 -or ($sections -join "`n") -notmatch '\.isr_vector\s+PROGBITS\s+08000000') {
        throw 'MCUboot vector table is not linked at 0x08000000.'
    }
    $programHeaders = & $readelf -lW $bootElf
    if (($programHeaders -join "`n") -match '\bRWE\b') {
        throw 'MCUboot contains an RWX load segment.'
    }
    foreach ($line in $programHeaders) {
        if ($line -match '^\s*LOAD\s+\S+\s+0x([0-9A-Fa-f]+)\s+0x([0-9A-Fa-f]+)\s+0x([0-9A-Fa-f]+)') {
            $address = [Convert]::ToUInt64($Matches[2], 16)
            $size = [Convert]::ToUInt64($Matches[3], 16)
            if ($address -ge 0x08000000 -and $address + $size -gt 0x08020000) {
                throw 'MCUboot load segment overlaps Primary.'
            }
        }
    }
    $symbols = & $nm $bootElf
    foreach ($requiredSymbol in @('boot_go', 'bootutil_verify_sig', 'flash_area_write',
            'flash_area_erase', 'uECC_verify', 'tc_sha256_final')) {
        if (($symbols -join "`n") -notmatch "(?m)\b$([regex]::Escape($requiredSymbol))\r?$") {
            throw "MCUboot ELF is missing required chain symbol: $requiredSymbol"
        }
    }
    $result = & (Join-Path $PSScriptRoot 'New-SignedOtaImage.ps1') `
        -KeyPath $key -Version '1.0.0+1' -SecurityCounter 1 -ImageKind Upgrade -OutputPath $image
    $bytes = [IO.File]::ReadAllBytes($image)
    if ($bytes.Length -lt 0x200 -or $bytes.Length -ge 0xD0000) {
        throw "Signed upgrade image must end before the MCUboot trailer; got $($bytes.Length) bytes."
    }
    if ([BitConverter]::ToUInt32($bytes, 0) -ne [uint32]2532554813) {
        throw 'Signed image has an invalid MCUboot magic value.'
    }
    if ([BitConverter]::ToUInt16($bytes, 8) -ne 0x200) {
        throw 'Signed image header size is not 512 bytes.'
    }
    $stackPointer = [BitConverter]::ToUInt32($bytes, 0x200)
    $resetVector = [BitConverter]::ToUInt32($bytes, 0x204)
    if ($stackPointer -lt 0x20000000 -or $stackPointer -gt 0x200C0000) {
        throw ('Signed image stack pointer is outside SRAM: 0x{0:X8}.' -f $stackPointer)
    }
    if (($resetVector -band 1) -ne 1 -or $resetVector -lt 0x08020201 -or $resetVector -ge 0x080F0000) {
        throw ('Signed image reset vector is outside the Primary payload: 0x{0:X8}.' -f $resetVector)
    }
    $magic = [byte[]](0x10, 0x00, 0x2D, 0xE1, 0x5D, 0x29, 0x41, 0x0B,
        0x8D, 0x77, 0x67, 0x9C, 0x11, 0x0F, 0x1F, 0x8A)
    $hasTrailerMagic = $bytes.Length -ge $magic.Length
    for ($index = 0; $hasTrailerMagic -and $index -lt $magic.Length; $index++) {
        $hasTrailerMagic = $bytes[$bytes.Length - $magic.Length + $index] -eq $magic[$index]
    }
    if ($hasTrailerMagic) {
        throw 'Signed upgrade image must not contain the MCUboot trailer magic.'
    }
    [pscustomobject]@{
        status = 'pass'
        upstream = "$($provenance.tag)@$($provenance.commit)"
        imageBytes = $result.ImageBytes
        imageSha256 = $result.ImageSha256
        bootloaderSha256 = (Get-FileHash -LiteralPath $bootElf -Algorithm SHA256).Hash.ToLowerInvariant()
        bootloaderBytes = (Get-Item -LiteralPath $bootElf).Length
        vectorAddress = '0x08020200'
        resetVector = ('0x{0:X8}' -f $resetVector)
    }
}
finally {
    if (Test-Path -LiteralPath $temporaryRoot) {
        Remove-Item -LiteralPath $temporaryRoot -Recurse -Force
    }
}
