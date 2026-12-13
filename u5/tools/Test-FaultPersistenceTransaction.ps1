$ErrorActionPreference = 'Stop'
$backend = Join-Path $PSScriptRoot '..\target\u5_w25q128_target_backend.c'
$text = Get-Content $backend -Raw
if ($text -match '\bHAL_OSPI_AutoPolling\s*\(') {
    throw 'W25Q128 backend must not use blocking HAL_OSPI_AutoPolling'
}
if ($text -notmatch 'taskYIELD\(\)') {
    throw 'W25Q128 status polling must yield between short transactions'
}
if ($text -notmatch 'read_status') {
    throw 'W25Q128 backend must expose one-shot status reads'
}
if ($text -notmatch 'recover_peripheral') {
    throw 'W25Q128 backend must recover the OCTOSPI peripheral after a failed transaction'
}
foreach ($requiredCall in @('HAL_OSPI_DeInit', 'HAL_OSPI_Init', 'HAL_OSPIM_Config',
                             'HAL_OSPI_DLYB_SetConfig')) {
    if ($text -notmatch ("\b" + $requiredCall + "\s*\(")) {
        throw "W25Q128 recovery must call $requiredCall"
    }
}
Write-Output 'PASS: cooperative W25Q128 status polling contract'
