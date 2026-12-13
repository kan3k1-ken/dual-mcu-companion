[CmdletBinding()]
param(
    [ValidatePattern('^\d+\.\d+\.\d+(\+\d+)?$')]
    [string]$Version = '1.0.0+1',
    [ValidateRange(0, [uint32]::MaxValue)]
    [uint32]$SecurityCounter = 1,
    [ValidatePattern('^\d+\.\d+\.\d+(\+\d+)?$')]
    [string]$UpgradeVersion = '1.0.1+0',
    [ValidateRange(0, [uint32]::MaxValue)]
    [uint32]$UpgradeSecurityCounter = 2
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $integrationRoot 'u5'
$artifactRoot = Join-Path $integrationRoot 'artifacts\u5\hardware'
$outputElf = Join-Path $u5Root 'target\artifacts\build\target.elf'
$secondarySlotBytes = 0xD0000
$temporaryRoot = Join-Path ([IO.Path]::GetTempPath()) `
    ('companion-u5-ota-hil-' + [guid]::NewGuid().ToString('N'))
$objcopy = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-objcopy.exe' } else { (Get-Command arm-none-eabi-objcopy -ErrorAction Stop).Source }
$readelf = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-readelf.exe' } else { (Get-Command arm-none-eabi-readelf -ErrorAction Stop).Source }
$linker = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-ld.exe' } else { (Get-Command arm-none-eabi-ld -ErrorAction Stop).Source }

foreach ($tool in @($objcopy, $readelf, $linker)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        throw "CubeCLT OTA HIL component is missing: $tool"
    }
}
$status = @(git -C $u5Root status --porcelain)
if ($LASTEXITCODE -ne 0 -or $status.Count -ne 0) {
    throw 'Refusing to create an OTA HIL image from a dirty U5 board-local worktree.'
}
$commit = (git -C $u5Root rev-parse HEAD).Trim().ToLowerInvariant()
if ($UpgradeVersion -eq $Version -or $UpgradeSecurityCounter -le $SecurityCounter) {
    throw 'The HIL Upgrade image must have a distinct, higher version and security counter than Factory.'
}
New-Item -ItemType Directory -Force -Path $temporaryRoot, $artifactRoot | Out-Null
$key = Join-Path $temporaryRoot 'hil-ephemeral-p256.pem'
$signedImage = Join-Path $temporaryRoot 'primary-confirmed.bin'
$upgradeImage = Join-Path $temporaryRoot 'secondary-upgrade.bin'
$upgradeSlotImage = Join-Path $temporaryRoot 'secondary-upgrade-slot.bin'
$rollbackImage = Join-Path $temporaryRoot 'factory-rollback-page.bin'
$combinedElf = Join-Path $temporaryRoot 'u5-ota-hil.elf'

try {
    $tools = & (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1')
    $python = $tools.Python
    $env:PYTHONPATH = $tools.PythonPath
    $imgtool = Join-Path $u5Root 'third_party\mcuboot-2.4.0\scripts\imgtool.py'
    & $python -3 $imgtool keygen --key $key --type ecdsa-p256
    if ($LASTEXITCODE -ne 0) { throw 'Unable to generate the ephemeral OTA HIL key.' }

    & (Join-Path $PSScriptRoot 'Invoke-McubootBuild.ps1') -SigningKeyPath $key
    $publicKeyTable = Join-Path $u5Root `
        'target\artifacts\mcuboot-build\generated\mcuboot_key_table.c'
    if (-not (Test-Path -LiteralPath $publicKeyTable -PathType Leaf)) {
        throw 'The ephemeral MCUboot public-key table was not generated.'
    }
    # The OTA-primary receiver must verify with the same temporary public key
    # as the bootloader that will later validate its staged Upgrade.
    & (Join-Path $PSScriptRoot 'Invoke-OtaAppBuild.ps1') -PublicKeyC $publicKeyTable
    $signed = & (Join-Path $PSScriptRoot 'New-SignedOtaImage.ps1') -KeyPath $key `
        -Version $Version -SecurityCounter $SecurityCounter -ImageKind Factory `
        -OutputPath $signedImage
    $upgrade = & (Join-Path $PSScriptRoot 'New-SignedOtaImage.ps1') -KeyPath $key `
        -Version $UpgradeVersion -SecurityCounter $UpgradeSecurityCounter -ImageKind Upgrade `
        -OutputPath $upgradeImage
    [byte[]]$upgradeBytes = [IO.File]::ReadAllBytes($upgradeImage)
    if ($upgradeBytes.Length -le 0 -or $upgradeBytes.Length -gt $secondarySlotBytes) {
        throw "Signed Upgrade image length $($upgradeBytes.Length) is outside the Secondary slot."
    }
    # The physical Secondary write covers the complete slot. Keep the MCUboot
    # trailer erased so its swap metadata is created only by MCUboot.
    [byte[]]$upgradeSlotBytes = [byte[]]::new($secondarySlotBytes)
    [Array]::Fill($upgradeSlotBytes, [byte]0xff)
    [Array]::Copy($upgradeBytes, $upgradeSlotBytes, $upgradeBytes.Length)
    [IO.File]::WriteAllBytes($upgradeSlotImage, $upgradeSlotBytes)

    $bootElf = Join-Path $u5Root `
        'target\artifacts\mcuboot-build\companion_u5_bootloader.elf'
    $bootBinary = Join-Path $temporaryRoot 'bootloader.bin'
    $bootObject = Join-Path $temporaryRoot 'bootloader.o'
    $primaryObject = Join-Path $temporaryRoot 'primary.o'
    $rollbackObject = Join-Path $temporaryRoot 'factory-rollback-page.o'
    $linkerScript = Join-Path $temporaryRoot 'ota-hil.ld'

    # Factory provisioning is explicit: a valid zero counter lets the signed
    # first image advance the anti-rollback state without accepting garbage.
    $rollbackBytes = [byte[]]::new(0x2000)
    [Array]::Fill($rollbackBytes, [byte]0xff)
    [byte[]]$record = 0x31, 0x4b, 0x42, 0x52, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    [uint64]$crc = 4294967295
    for ($index = 0; $index -lt 12; ++$index) {
        $crc = ($crc -bxor [uint64]$record[$index]) -band 4294967295
        for ($bit = 0; $bit -lt 8; ++$bit) {
            $crc = if (($crc -band 1) -ne 0) {
                (($crc -shr 1) -bxor [uint64]3988292384) -band 4294967295
            } else {
                ($crc -shr 1) -band 4294967295
            }
        }
    }
    $crc = ($crc -bxor [uint64]4294967295) -band 4294967295
    for ($index = 0; $index -lt 4; ++$index) {
        $record[12 + $index] = [byte](($crc -shr (8 * $index)) -band 0xff)
    }
    [Array]::Copy($record, $rollbackBytes, $record.Length)
    [IO.File]::WriteAllBytes($rollbackImage, $rollbackBytes)
    & $objcopy -O binary $bootElf $bootBinary
    if ($LASTEXITCODE -ne 0) { throw 'Unable to extract the bootloader binary.' }
    & $objcopy -I binary -O elf32-littlearm -B arm $bootBinary $bootObject `
        --rename-section '.data=.bootloader,alloc,load,readonly,data,contents'
    if ($LASTEXITCODE -ne 0) { throw 'Unable to create the bootloader HIL object.' }
    & $objcopy -I binary -O elf32-littlearm -B arm $signedImage $primaryObject `
        --rename-section '.data=.ota_primary,alloc,load,readonly,data,contents'
    if ($LASTEXITCODE -ne 0) { throw 'Unable to create the Primary HIL object.' }
    & $objcopy -I binary -O elf32-littlearm -B arm $rollbackImage $rollbackObject `
        --rename-section '.data=.factory_rollback,alloc,load,readonly,data,contents'
    if ($LASTEXITCODE -ne 0) { throw 'Unable to create the factory rollback HIL object.' }
    @'
PHDRS
{
  boot PT_LOAD FLAGS(5);
  primary PT_LOAD FLAGS(4);
  persistent PT_LOAD FLAGS(4);
}
SECTIONS
{
  . = 0x08000000;
  .bootloader : { KEEP(*(.bootloader)) } :boot
  . = 0x08020000;
  .ota_primary : { KEEP(*(.ota_primary)) } :primary
  . = 0x081D4000;
  .factory_rollback : { KEEP(*(.factory_rollback)) } :persistent
}
'@ | Set-Content -LiteralPath $linkerScript -Encoding ascii
    & $linker -T $linkerScript --just-symbols=$bootElf -o $combinedElf `
        $bootObject $primaryObject $rollbackObject
    if ($LASTEXITCODE -ne 0) { throw 'Unable to link the OTA HIL ELF segments.' }

    $programHeaders = & $readelf -lW $combinedElf
    $loadLines = @($programHeaders | Where-Object { $_ -match '^\s*LOAD\s' })
    if ($LASTEXITCODE -ne 0 -or $loadLines.Count -ne 3 -or
        ($loadLines -join "`n") -notmatch '0x08000000\s+0x08000000' -or
        ($loadLines -join "`n") -notmatch '0x08020000\s+0x08020000\s+0x0?d0000\s+0x0?d0000' -or
        ($loadLines -join "`n") -notmatch '0x081d4000\s+0x081d4000\s+0x02000\s+0x02000') {
        throw "OTA HIL ELF loadable segments are invalid: $($loadLines -join '; ')"
    }
    Copy-Item -LiteralPath $combinedElf -Destination $outputElf -Force

    $manifestPath = Join-Path $artifactRoot "u5-ota-hil-image-$($commit.Substring(0, 8)).json"
    $upgradeArtifactPath = Join-Path $artifactRoot "u5-ota-upgrade-$($commit.Substring(0, 8)).bin"
    Copy-Item -LiteralPath $upgradeSlotImage -Destination $upgradeArtifactPath -Force
    $manifest = [ordered]@{
        schemaVersion = 1
        kind = 'u5-ota-hil-image-v1'
        generatedAt = [DateTime]::UtcNow.ToString('o')
        commit = $commit
        signingKey = 'ephemeral-test-only; private key deleted after generation'
        version = $Version
        securityCounter = $SecurityCounter
        bootloaderSha256 = (Get-FileHash -LiteralPath $bootElf -Algorithm SHA256).Hash.ToLowerInvariant()
        signedPrimarySha256 = $signed.ImageSha256
        signedUpgrade = [ordered]@{
            path = ('artifacts/u5/hardware/' + [IO.Path]::GetFileName($upgradeArtifactPath))
            sha256 = (Get-FileHash -LiteralPath $upgradeSlotImage -Algorithm SHA256).Hash.ToLowerInvariant()
            bytes = $secondarySlotBytes
            signedImageSha256 = $upgrade.ImageSha256
            signedImageBytes = $upgrade.ImageBytes
            slotAddress = '0x080F0000'
            version = $upgrade.Version
            securityCounter = $upgrade.SecurityCounter
        }
        factoryRollbackCounter = 0
        factoryRollbackPageSha256 = (Get-FileHash -LiteralPath $rollbackImage -Algorithm SHA256).Hash.ToLowerInvariant()
        combinedElfSha256 = (Get-FileHash -LiteralPath $outputElf -Algorithm SHA256).Hash.ToLowerInvariant()
        combinedElfPath = 'u5/target/artifacts/build/target.elf'
    }
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath -Encoding utf8
    [pscustomobject]@{ ManifestPath = $manifestPath; ElfPath = $outputElf; Commit = $commit }
}
finally {
    if (Test-Path -LiteralPath $temporaryRoot) {
        Remove-Item -LiteralPath $temporaryRoot -Recurse -Force
    }
}
