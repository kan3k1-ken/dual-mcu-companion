[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $integrationRoot 'u5'
$tools = & (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1')
$python = $tools.Python
$env:PYTHONPATH = $tools.PythonPath
$imgtool = Join-Path $u5Root 'third_party\mcuboot-2.4.0\scripts\imgtool.py'
$temporaryRoot = Join-Path $env:TEMP ('companion-u5-malformed-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporaryRoot | Out-Null

function Assert-VerifyRejected([string]$Image, [string]$Key, [string]$Case) {
    $result = & $python -3 $imgtool verify --key $Key $Image 2>&1
    if ($LASTEXITCODE -eq 0) { throw "Malformed OTA image was accepted: $Case" }
    Write-Output "REJECTED: $Case"
}

try {
    $signingKey = Join-Path $temporaryRoot 'signing.pem'
    $wrongKey = Join-Path $temporaryRoot 'wrong.pem'
    $validImage = Join-Path $temporaryRoot 'valid.bin'
    foreach ($key in @($signingKey, $wrongKey)) {
        & $python -3 $imgtool keygen --key $key --type ecdsa-p256
        if ($LASTEXITCODE -ne 0) { throw "Unable to generate negative-test key: $key" }
    }
    & (Join-Path $PSScriptRoot 'New-SignedOtaImage.ps1') -KeyPath $signingKey `
        -Version '1.0.0+1' -SecurityCounter 1 -ImageKind Upgrade -OutputPath $validImage | Out-Null
    & $python -3 $imgtool verify --key $signingKey $validImage
    if ($LASTEXITCODE -ne 0) { throw 'Valid control image failed verification.' }
    Assert-VerifyRejected $validImage $wrongKey 'wrong-public-key'

    $valid = [IO.File]::ReadAllBytes($validImage)
    [uint16]$headerSize = [BitConverter]::ToUInt16($valid, 8)
    [uint32]$imageSize = [BitConverter]::ToUInt32($valid, 12)
    $tlvOffset = [int]$headerSize + [int]$imageSize
    if ($headerSize -ne 0x200 -or $tlvOffset -ge $valid.Length - 4) {
        throw 'Valid control image has an unexpected header/TLV layout.'
    }
    $cases = @(
        @{ Name = 'header-magic'; Offset = 0; Xor = 0x01 },
        @{ Name = 'header-size'; Offset = 8; Xor = 0x10 },
        @{ Name = 'payload-hash'; Offset = [int]$headerSize; Xor = 0x01 },
        @{ Name = 'tlv-magic'; Offset = $tlvOffset; Xor = 0x01 },
        @{ Name = 'tlv-length'; Offset = $tlvOffset + 2; Xor = 0x80 }
    )
    foreach ($case in $cases) {
        $bytes = [byte[]]$valid.Clone()
        $bytes[$case.Offset] = $bytes[$case.Offset] -bxor $case.Xor
        $path = Join-Path $temporaryRoot ($case.Name + '.bin')
        [IO.File]::WriteAllBytes($path, $bytes)
        Assert-VerifyRejected $path $signingKey $case.Name
    }
    $global:LASTEXITCODE = 0
    Write-Output 'OTA malformed-image contract: PASS (6/6 rejected)'
}
finally {
    if (Test-Path -LiteralPath $temporaryRoot) {
        Remove-Item -LiteralPath $temporaryRoot -Recurse -Force
    }
}
