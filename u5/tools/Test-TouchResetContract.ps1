[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$ioc = Get-Content (Join-Path $u5Root 'target\target.ioc') -Raw
$header = Get-Content (Join-Path $u5Root 'target\Core\Inc\main.h') -Raw
$gpio = Get-Content (Join-Path $u5Root 'target\Core\Src\gpio.c') -Raw
$main = Get-Content (Join-Path $u5Root 'target\Core\Src\main.c') -Raw

if ($header -notmatch '#define LCD_RST_Pin GPIO_PIN_8' -or
    $header -notmatch '#define TP_RST_Pin GPIO_PIN_11') {
    throw 'Display and touch reset pins must be declared as separate PA8 and PA11 contracts.'
}
if ($ioc -notmatch 'PA8\.Signal=GPIO_Output' -or
    $ioc -notmatch 'PA11\.Signal=GPIO_Output' -or
    $ioc -notmatch 'PA11\.GPIO_Label=TP_RST') {
    throw 'CubeMX configuration must declare PA8/LCD_RST and PA11/TP_RST as separate outputs.'
}
if ($gpio -notmatch 'GPIO_PIN_4\|GPIO_PIN_8\|GPIO_PIN_11') {
    throw 'Generated GPIO initialization must configure PA11 with the existing display GPIO outputs.'
}
$recovery = $main.Split('static bool recover_local_touch_controller', 2)[1].Split('static bool write_local_mpu6050_register', 2)[0]
if ($recovery -notmatch 'TP_RST_GPIO_Port, TP_RST_Pin, GPIO_PIN_RESET' -or
    $recovery -notmatch 'TP_RST_GPIO_Port, TP_RST_Pin, GPIO_PIN_SET' -or
    $recovery -match 'GPIO_PIN_8') {
    throw 'Touch recovery must drive TP_RST only and must never drive LCD_RST/PA8.'
}

Write-Host 'PASS: touch recovery is electrically isolated from LCD reset.'
