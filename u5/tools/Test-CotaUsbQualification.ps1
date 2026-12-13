[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
foreach ($usbPolicy in @($false, $true)) {
    foreach ($testName in @('Test-CotaHealthTarget.ps1', 'Test-CotaDecisionAuthorizer.ps1',
                           'Test-CotaDecisionTarget.ps1', 'Test-CotaPairedRollback.ps1')) {
        & (Join-Path $PSScriptRoot $testName) -UsbBoardOnly:$usbPolicy
    }
}
Write-Output 'U5 full-product and explicit USB board policy matrix PASS'
