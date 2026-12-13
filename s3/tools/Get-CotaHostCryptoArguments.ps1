function Get-CotaHostCryptoArguments {
    $integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
    $taskSegment = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'direct-run' } else { $env:EMBEDDED_TASK_ID }
    if ($taskSegment -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') { throw 'Invalid S3 host crypto task ID.' }
    $build = Join-Path $integrationRoot "artifacts/s3/host-tests/$taskSegment/crypto"
    $sdk = Join-Path $env:USERPROFILE '.platformio/packages/framework-espidf/components/mbedtls/mbedtls'
    $library = Join-Path $build 'mbedtls-build/library/libmbedcrypto.a'
    if ($env:COMPANION_S3_HOST_CRYPTO_READY -cne $build -or -not (Test-Path -LiteralPath $library)) {
        New-Item -ItemType Directory -Force -Path $build | Out-Null
        $log = Join-Path $build 'build.log'
        $compiler = (Get-Command clang -ErrorAction Stop).Source
        & cmake -S (Join-Path $integrationRoot 's3/tests/host/cota_pair_crypto') -B $build -G Ninja `
            "-DCMAKE_C_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release "-DMBEDTLS_SOURCE=$sdk" *> $log
        if ($LASTEXITCODE -ne 0) { Get-Content $log -Tail 20 | Write-Host; throw 'S3 host crypto configure failed.' }
        & cmake --build $build --target mbedcrypto --parallel 4 *>> $log
        if ($LASTEXITCODE -ne 0) { Get-Content $log -Tail 20 | Write-Host; throw 'S3 host crypto build failed.' }
        $env:COMPANION_S3_HOST_CRYPTO_READY = $build
    }
    $env:COMPANION_S3_HOST_MBEDTLS_SOURCE = $sdk
    $env:COMPANION_S3_HOST_MBEDCRYPTO_LIBRARY = $library
    return @('-I', (Join-Path $sdk 'include'), '-I', (Join-Path $integrationRoot 'contracts'),
        (Join-Path $integrationRoot 's3/app/s3_cota_pair_auth.c'), $library, '-lbcrypt')
}
