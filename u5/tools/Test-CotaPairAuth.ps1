[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $root '..'))
$tinycrypt = Join-Path $root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$output = Join-Path $integrationRoot 'artifacts\u5\host-tests\test_u5_cota_pair_auth.exe'
# Independent SHA-256/HMAC/CRC32 vectors using synthetic device identities.
$vectors = @(
    '0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20'
    '434f54412d504149522d415554482d5631003c63f4200fbd2964c39cdada35641a15020000000001a0a1a2a3a4a5a6a7a8a9aaab0300000004000000050000002122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f40'
    '6eab58e384759fd3'
    'd4507394569614bee1dc6b5863019551a9cec373f169a676580665efdd9ea00d'
    '2ebba04fe2188c2a7d946355b6164088143d1b92166165630aa539e1ee19e5c5'
    'bf97708e3adba054afbd015af1c129e6'
    '2b3bab96d3a19222eb0355e0ceae8bd37f3e4423457740800f3b358e8dae0980'
    '0bbbe7eda6d5ad2a5416b547629678104266d5a291c2798feca191762e5a47a2'
    'c33c02060200040000000000bf97708e3adba054afbd015af1c129e606000000434f5453485ccf58c21eabfb3cd23e70000ac5bbad8687c7'
    'c33c020602010d0000000000bf97708e3adba054afbd015af1c129e606000000434f54532d726573706f6e73653e394a83563d0b2f710fe23cb1f9ecd6b1cb91e2'
)
$compiler = (Get-Command clang -ErrorAction Stop).Source
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $root 'app') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $root 'tests\host\test_u5_cota_pair_auth.c') `
    (Join-Path $root 'app\u5_cota_link.c') `
    (Join-Path $root 'app\u5_cota_pair_auth.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA pair-auth host build failed.' }
& $output @vectors
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA pair-auth vector test failed.' }

# Independent Python hashlib/zlib fixture: shared CPR1 storage wire format,
# public test key only. Never use this record for device provisioning.
$recordOutput = Join-Path $integrationRoot 'artifacts\u5\host-tests\test_u5_cota_pair_record.exe'
& $compiler -std=c11 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $root 'app') -I (Join-Path $root 'bsp') `
    -I (Join-Path $integrationRoot 'contracts') -I (Join-Path $tinycrypt 'include') `
    (Join-Path $root 'tests\host\test_u5_cota_pair_record.c') `
    (Join-Path $root 'app\u5_cota_pair_record.c') `
    (Join-Path $root 'app\u5_cota_pair_auth.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $recordOutput
if ($LASTEXITCODE -ne 0) { throw 'U5 pair-record host build failed.' }
$recordVector = '43505231030000000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f206eab58e384759fd3020000000001a0a1a2a3a4a5a6a7a8a9aaabe3877f53'
& $recordOutput $recordVector
if ($LASTEXITCODE -ne 0) { throw 'U5 pair-record host test failed.' }
