[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$requirements = Join-Path $PSScriptRoot 'requirements-mcuboot-imgtool.txt'
$dependencyRoot = Join-Path $integrationRoot 'u5\target\artifacts\mcuboot-python'
$stamp = Join-Path $dependencyRoot 'requirements.sha256'
$python = (Get-Command py -ErrorAction Stop).Source
$requiredHash = (Get-FileHash -LiteralPath $requirements -Algorithm SHA256).Hash.ToLowerInvariant()
$installedHash = if (Test-Path -LiteralPath $stamp -PathType Leaf) {
    (Get-Content -LiteralPath $stamp -Raw).Trim()
} else {
    ''
}

if ($installedHash -ne $requiredHash) {
    New-Item -ItemType Directory -Force -Path $dependencyRoot | Out-Null
    & $python -3 -m pip install --disable-pip-version-check --upgrade `
        --target $dependencyRoot --requirement $requirements
    if ($LASTEXITCODE -ne 0) {
        throw "MCUboot imgtool dependency provisioning failed with exit code $LASTEXITCODE."
    }
    Set-Content -LiteralPath $stamp -Value $requiredHash -Encoding ascii -NoNewline
}

$env:PYTHONPATH = $dependencyRoot
& $python -3 -c 'import cryptography, intelhex, click, cbor2, yaml; print("MCUboot imgtool dependencies: PASS")'
if ($LASTEXITCODE -ne 0) {
    throw 'MCUboot imgtool dependency import check failed.'
}

[pscustomobject]@{
    Python = $python
    PythonPath = $dependencyRoot
    RequirementsSha256 = $requiredHash
}
