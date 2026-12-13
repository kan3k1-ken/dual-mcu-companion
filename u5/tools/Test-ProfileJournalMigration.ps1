$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$outputRoot = Join-Path $integrationRoot 'artifacts\u5\host-tests\lane-contracts'
$output = Join-Path $outputRoot 'test_u5_profile_journal_migration.exe'
$compiler = (Get-Command cc -ErrorAction Stop).Source
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null

& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror `
    "-I$(Join-Path $integrationRoot 'u5\app')" `
    "-I$(Join-Path $integrationRoot 'contracts')" `
    (Join-Path $integrationRoot 'u5\tests\host\test_u5_profile_journal_migration.c') `
    (Join-Path $integrationRoot 'u5\app\profile_emotion_persistence.c') `
    (Join-Path $integrationRoot 'u5\app\profile_emotion_service.c') `
    -o $output
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& $output
exit $LASTEXITCODE
