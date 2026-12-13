[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-u5-snapshot-consumer-20260925\focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_u5_snapshot_owner.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3\app'),
    (Join-Path $projectRoot 's3\tests\host\test_s3_cota_u5_snapshot_owner.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_link.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_snapshot.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_session_owner.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_u5_snapshot_owner.c'),
    '-o', $executable
)
$compileOutput = @(& $compiler @arguments @cotaHostCryptoArguments 2>&1)
$compileCode = $LASTEXITCODE
$lines = @('RUN: clang C11 S3 U5 reciprocal SNAPSHOT owner') + $compileOutput
if ($compileCode -eq 0) {
    $testOutput = @(& $executable 2>&1)
    $testCode = $LASTEXITCODE
    $lines += $testOutput
} else {
    $testCode = $compileCode
}
if ($testCode -eq 0) {
    $readExecutable = Join-Path $outputRoot 'test_s3_cota_read_service.exe'
    $readArguments = @(
        '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-I', (Join-Path $projectRoot 's3\tests\host\stubs'),
        '-I', (Join-Path $projectRoot 's3\app'),
        '-I', (Join-Path $projectRoot 's3\target'),
        (Join-Path $projectRoot 's3\tests\host\test_s3_cota_read_service.c'),
        (Join-Path $projectRoot 's3\target\cota_read_service.c'),
        (Join-Path $projectRoot 's3\app\s3_cota_link.c'),
        (Join-Path $projectRoot 's3\app\s3_cota_snapshot.c'),
        (Join-Path $projectRoot 's3\app\s3_cota_session_owner.c'),
        '-o', $readExecutable
    )
    $lines += 'RUN: clang C11 S3 reciprocal SNAPSHOT responder'
    $readCompileOutput = @(& $compiler @cotaHostCryptoArguments @readArguments 2>&1)
    $lines += $readCompileOutput
    $testCode = $LASTEXITCODE
    if ($testCode -eq 0) {
        $readTestOutput = @(& $readExecutable 2>&1)
        $testCode = $LASTEXITCODE
        $lines += $readTestOutput
    }
}
$lines += "EXIT: $testCode"
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
$lines | Write-Output
exit $testCode
