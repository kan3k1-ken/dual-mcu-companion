[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$environmentRoot = (& (Join-Path $root 'tools\Resolve-EmbeddedEnvironment.ps1')).Trim()
$python = Join-Path $environmentRoot '.venv\Scripts\python.exe'
$tests = Join-Path $PSScriptRoot 'test_hil_flash_scope.py'
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) { throw "Embedded Python is unavailable: $python" }
& $python -B $tests
if ($LASTEXITCODE -ne 0) { throw 'U5 HIL flash-scope guard tests failed.' }
Write-Output 'PASS: U5 HIL flash-scope guard tests'
