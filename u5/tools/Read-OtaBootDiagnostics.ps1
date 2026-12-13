[CmdletBinding(DefaultParameterSetName = 'Symbolized')]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [Parameter(Mandatory = $true, ParameterSetName = 'Symbolized')][string]$FlashEvidencePath,
    [Parameter(Mandatory = $true, ParameterSetName = 'RawBoot')][string]$PrimaryHeaderPath,
    [string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $root 'u5'
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = 'u5-ota-boot-diag-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') }
$status = @(git -C $u5Root status --porcelain)
if ($LASTEXITCODE -ne 0 -or $status.Count -ne 0) {
    throw 'Refusing OTA boot diagnostics from a dirty U5 board-local worktree.'
}
$hardwareRoot = [IO.Path]::GetFullPath((Join-Path $root 'artifacts\u5\hardware')).TrimEnd('\')
$mcubootMagic = [Convert]::ToUInt32('96F3B83D', 16)
$usart1Base = 0x40013800
$symbolized = $PSCmdlet.ParameterSetName -eq 'Symbolized'
$actualHash = $null
$rawHeaderHash = $null
$resolvedHeaderPath = $null
if ($symbolized) {
    $elf = Join-Path $u5Root 'target\artifacts\build\target.elf'
    $applicationElf = Join-Path $u5Root 'target\artifacts\ota-app-build\target.elf'
    $evidence = Get-Content -LiteralPath $FlashEvidencePath -Raw | ConvertFrom-Json
    $actualHash = (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($evidence.kind -ne 'u5-flash-evidence-v1' -or $evidence.verified -ne $true -or
        $evidence.artifact.sha256 -ne $actualHash) {
        throw 'Flash evidence does not match the current OTA HIL ELF.'
    }
} else {
    $resolvedHeaderPath = [IO.Path]::GetFullPath($PrimaryHeaderPath)
    if (-not $resolvedHeaderPath.StartsWith($hardwareRoot + '\', [StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $resolvedHeaderPath -PathType Leaf) -or
        (Get-Item -LiteralPath $resolvedHeaderPath).Length -ne 32) {
        throw 'Raw boot diagnostics require an existing 32-byte Primary header under artifacts/u5/hardware.'
    }
    [byte[]]$header = [IO.File]::ReadAllBytes($resolvedHeaderPath)
    if ([BitConverter]::ToUInt32($header, 0) -ne $mcubootMagic -or
        [BitConverter]::ToUInt16($header, 8) -ne 0x0200) {
        throw 'Raw boot diagnostics require a valid MCUboot Primary image header.'
    }
    $rawHeaderHash = (Get-FileHash -LiteralPath $resolvedHeaderPath -Algorithm SHA256).Hash.ToLowerInvariant()
}

$openocd = 'D:\CodexTools\OpenOCD-0.12.0-7\xpack-openocd-0.12.0-7\bin\openocd.exe'
$scripts = 'D:\CodexTools\OpenOCD-0.12.0-7\xpack-openocd-0.12.0-7\openocd\scripts'
$gdb = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-gdb.exe' } else { (Get-Command arm-none-eabi-gdb -ErrorAction Stop).Source }
foreach ($tool in @($openocd, $gdb)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "U5 OTA diagnostic tool missing: $tool" }
}
$artifactRoot = $hardwareRoot
$openocdLog = Join-Path $artifactRoot "u5-ota-boot-diag-$RunId-openocd.log"
$gdbScript = Join-Path ([IO.Path]::GetTempPath()) "u5-ota-boot-diag-$RunId.gdb"
$gdbOutput = Join-Path ([IO.Path]::GetTempPath()) "u5-ota-boot-diag-$RunId.txt"
$port = 33335
try {
    $gdbCommands = @('set pagination off')
    if ($PSCmdlet.ParameterSetName -eq 'Symbolized') {
        $gdbSymbolElf = if (Test-Path -LiteralPath $applicationElf -PathType Leaf) {
            $applicationElf
        } else {
            $elf
        }
        $gdbCommands += "file `"$($gdbSymbolElf.Replace('\', '/'))`""
    } else {
        $gdbCommands += 'set architecture armv8-m.main'
    }
    $gdbCommands += @(
        "target extended-remote :$port"
        'info registers pc'
        'x/wx 0x200000ac'
        'x/i $pc'
    )
    if ($PSCmdlet.ParameterSetName -eq 'RawBoot') {
        # STM32U575 CMSIS: USART1_NS is 0x40013800. These reads observe only
        # enable, baud and completion/error state after a historical rollback.
        $gdbCommands += @(
            "x/wx 0x$($usart1Base.ToString('x8'))"
            "x/wx 0x$((($usart1Base + 0x0c)).ToString('x8'))"
            "x/wx 0x$((($usart1Base + 0x1c)).ToString('x8'))"
        )
    }
    if ($PSCmdlet.ParameterSetName -eq 'Symbolized') {
        $gdbCommands += @(
            'p/x g_u5_runtime_task_fault'
            'p/x g_u5_ui_task_fault'
            'p/x g_u5_runtime_failure_stage'
            'p/x g_u5_fault_pc'
            'p/x g_u5_fault_exception_number'
            'p/x g_u5_fault_cfsr'
            'p/x g_u5_fault_hfsr'
        )
    }
    # The diagnostic attaches with OpenOCD's `halt`; resume before detach so this
    # read-only observation cannot strand an application or ROM bootloader halted.
    $gdbCommands += @('monitor resume', 'detach', 'quit')
    $gdbCommands | Set-Content -LiteralPath $gdbScript -Encoding ascii
    $arguments = @(
        "-f `"$(Join-Path $scripts 'interface\stlink.cfg')`"",
        '-c "adapter serial 001F00333234511037333934"',
        "-f `"$(Join-Path $scripts 'target\stm32u5x.cfg')`"",
        "-c `"gdb_port $port`"", '-c "tcl_port disabled"', '-c "telnet_port disabled"',
        '-c "init; halt"'
    ) -join ' '
    $server = Start-Process -FilePath $openocd -ArgumentList $arguments `
        -RedirectStandardOutput $openocdLog -RedirectStandardError ($openocdLog + '.stderr') `
        -WindowStyle Hidden -PassThru
    $deadline = (Get-Date).AddSeconds(15)
    do {
        Start-Sleep -Milliseconds 200
        $ready = (Test-Path -LiteralPath $openocdLog) -and
            ((Get-Content -LiteralPath $openocdLog -Raw) -match "Listening on port $port")
    } while (-not $ready -and (Get-Date) -lt $deadline)
    if (-not $ready -and (Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue)) {
        $ready = $true
    }
    if (-not $ready) { throw 'OpenOCD did not become ready for the read-only OTA diagnostic session.' }
    & $gdb -q -batch -x $gdbScript 2>&1 | Tee-Object -FilePath $gdbOutput
    if ($LASTEXITCODE -ne 0) { throw "U5 OTA GDB diagnostic failed with exit code $LASTEXITCODE." }
    $output = Get-Content -LiteralPath $gdbOutput -Raw
    $pcMatch = [regex]::Match($output, 'pc\s+0x([0-9a-fA-F]+)')
    $stateMatch = [regex]::Match($output, '0x200000ac(?:\s+<[^>]+>)?:\s+0x([0-9a-fA-F]+)')
    if (-not $pcMatch.Success -or -not $stateMatch.Success) {
        throw 'U5 OTA diagnostic did not return PC and bootloader state.'
    }
    $uart1 = $null
    if ($PSCmdlet.ParameterSetName -eq 'RawBoot') {
        $registerMatches = [regex]::Matches($output, '(?m)^0x400138(?:00|0c|1c):\s+0x([0-9a-fA-F]+)')
        if ($registerMatches.Count -ne 3) {
            throw 'U5 raw boot diagnostic did not return all USART1 registers.'
        }
        $uart1 = [ordered]@{
            base = '0x40013800'
            cr1 = ('0x' + $registerMatches[0].Groups[1].Value.ToLowerInvariant())
            brr = ('0x' + $registerMatches[1].Groups[1].Value.ToLowerInvariant())
            isr = ('0x' + $registerMatches[2].Groups[1].Value.ToLowerInvariant())
        }
    }
    [ordered]@{
        schemaVersion = 1
        kind = 'u5-ota-boot-diagnostic-v1'
        runId = $RunId
        generatedAt = [DateTime]::UtcNow.ToString('o')
        commit = (git -C $u5Root rev-parse HEAD).Trim().ToLowerInvariant()
        symbolized = $symbolized
        elfSha256 = $actualHash
        rawPrimaryHeaderPath = if ($null -eq $resolvedHeaderPath) { $null } else { 'artifacts/u5/hardware/' + [IO.Path]::GetFileName($resolvedHeaderPath) }
        rawPrimaryHeaderSha256 = $rawHeaderHash
        usart1 = $uart1
        pc = ('0x' + $pcMatch.Groups[1].Value.ToLowerInvariant())
        diagnostic = ('0x' + $stateMatch.Groups[1].Value.ToLowerInvariant())
        openocdLog = $openocdLog
        gdbOutput = $gdbOutput
        readOnly = $true
    } | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $artifactRoot "u5-ota-boot-diag-$RunId.json") -Encoding utf8
} finally {
    if ($null -ne $server -and -not $server.HasExited) {
        $server.Kill()
        $server.WaitForExit()
    }
    Remove-Item -LiteralPath $gdbScript -Force -ErrorAction SilentlyContinue
}
