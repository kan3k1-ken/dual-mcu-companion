[CmdletBinding()]
param([switch]$CleanHeadCli)

$ErrorActionPreference = 'Stop'
$previousPythonPath = $env:PYTHONPATH
try {
    foreach ($name in @('Build-CotaTrustCodec.ps1', 'New-CotaTrustBootstrap.ps1', 'Test-CotaTrustBootstrap.ps1')) {
        $tokens = $null
        $parseErrors = $null
        [Management.Automation.Language.Parser]::ParseFile(
            (Join-Path $PSScriptRoot $name), [ref]$tokens, [ref]$parseErrors) | Out-Null
        if ($parseErrors.Count -ne 0) { throw ($parseErrors | Out-String) }
    }
    $runtime = @(& (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1'))[-1]
    $env:PYTHONPATH = $runtime.PythonPath
    $codec = & (Join-Path $PSScriptRoot 'Build-CotaTrustCodec.ps1')
    $testArguments = @('-3', '-B', (Join-Path $PSScriptRoot '..\tests\tools\test_cota_trust_bootstrap.py'), '--codec', $codec.Path)
    if ($CleanHeadCli) { $testArguments += '--clean-head-cli' }
    & $runtime.Python @testArguments
    if ($LASTEXITCODE -ne 0) { throw 'Offline first Trust bootstrap tests failed.' }
} finally { $env:PYTHONPATH = $previousPythonPath }
