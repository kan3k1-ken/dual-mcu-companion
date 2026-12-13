[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$root = Split-Path -Parent $u5Root
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_uart.exe'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
& $compiler -std=c11 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $u5Root 'app') -I (Join-Path $tinycrypt 'include') `
    -I (Join-Path $u5Root 'bsp') -I (Join-Path $root 'contracts') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_uart.c') `
    (Join-Path $u5Root 'app\u5_cota_link.c') `
    (Join-Path $u5Root 'app\u5_cota_pair_auth.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') `
    (Join-Path $u5Root 'bsp\u5_s3_uart_adapter.c') `
    (Join-Path $root 'contracts\uart_protocol.c') `
    (Join-Path $root 'contracts\observation_protocol.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA UART host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA UART host test failed.' }

$dmaRingContract = Join-Path $PSScriptRoot 'Test-CotaDmaRing.ps1'
& powershell -NoProfile -ExecutionPolicy Bypass -File $dmaRingContract
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA DMA ring host test failed.' }

$mainPath = Join-Path $u5Root 'target\Core\Src\main.c'
$main = [IO.File]::ReadAllText($mainPath)
$start = $main.IndexOf('static void recover_s3_uart_receive(uint32_t now_ms) {')
$end = $main.IndexOf('static void refresh_s3_uart_link(', $start)
if ($start -lt 0 -or $end -le $start) { throw 'Live USART3 recovery binding not found.' }
$binding = $main.Substring($start, $end - $start)
$buildDirectory = Split-Path -Parent $output
[IO.File]::WriteAllText((Join-Path $buildDirectory 'cota_recovery_binding.inc'), $binding)
$bindingOutput = Join-Path $buildDirectory 'test_u5_cota_recovery_binding.exe'
& $compiler -std=c11 -Wall -Wextra -Werror -I $buildDirectory `
    (Join-Path $u5Root 'tests\host\test_u5_cota_recovery_binding.c') -o $bindingOutput
if ($LASTEXITCODE -ne 0) { throw 'U5 target recovery binding host build failed.' }
& $bindingOutput
if ($LASTEXITCODE -ne 0) { throw 'U5 target recovery binding host test failed.' }
