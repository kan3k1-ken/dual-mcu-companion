[CmdletBinding()]
param([string]$OutputRoot)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$dir=if ([string]::IsNullOrWhiteSpace($OutputRoot)) { Join-Path $root '../artifacts/s3/cota-reconnect-20260912' } else { [IO.Path]::GetFullPath($OutputRoot) }
$out=Join-Path $dir 'test-reconnect.exe'
$src=Get-Content (Join-Path $root 'target/u5_uart_backend.c') -Raw
$start=$src.IndexOf('bool companion_s3_u5_uart_backend_cota_boundary(')
$end=$src.IndexOf('void companion_s3_u5_uart_backend_deinit(', $start)
if($start -lt 0 -or $end -le $start){throw 'Boundary source not found'}
New-Item -ItemType Directory -Force $dir | Out-Null
[IO.File]::WriteAllText((Join-Path $dir 'boundary.inc'),$src.Substring($start,$end-$start))
$shared = Join-Path $root '../contracts'
& clang @cotaHostCryptoArguments -I $dir -std=c11 -Wall -Wextra -Wpedantic -Werror -I (Join-Path $root 'app') -I $shared (Join-Path $root 'tests/test_cota_reconnect.c') (Join-Path $root 'app/s3_cota_reconnect.c') (Join-Path $root 'app/s3_cota_session_owner.c') (Join-Path $root 'app/s3_cota_link.c') (Join-Path $root 'app/s3_u5_uart_multiplexer.c') (Join-Path $shared 'uart_protocol.c') -o $out
if($LASTEXITCODE){throw 'Reconnect test compile failed'}
& $out
if($LASTEXITCODE){throw 'Reconnect test failed'}
