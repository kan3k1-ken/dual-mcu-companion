[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$previousPythonPath = $env:PYTHONPATH
try {
    $runtime = @(& (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1'))[-1]
    $env:PYTHONPATH = $runtime.PythonPath
    foreach ($name in @('New-OtaMaintenanceImage.ps1', 'Test-OtaMaintenance.ps1')) {
        $tokens = $null
        $parseErrors = $null
        [Management.Automation.Language.Parser]::ParseFile(
            (Join-Path $PSScriptRoot $name), [ref]$tokens, [ref]$parseErrors) | Out-Null
        if ($parseErrors.Count -ne 0) { throw ($parseErrors | Out-String) }
    }
    & $runtime.Python -3 -B (Join-Path $PSScriptRoot '..\tests\tools\test_ota_maintenance.py')
    if ($LASTEXITCODE -ne 0) { throw 'U5 maintenance tooling tests failed.' }
} finally {
    $env:PYTHONPATH = $previousPythonPath
}
