[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integration = Split-Path -Parent $project
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $integration 'artifacts/s3/cota-usb-qualification-20261007/policy-matrix.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$shell = (Get-Command pwsh -ErrorAction Stop).Source
$lines = [Collections.Generic.List[string]]::new()
$passed = 0
try {
    foreach ($scope in @('full', 'usb')) {
        foreach ($check in @('U5HealthOwner', 'PairFinalization', 'PairedRollback', 'SdkSafetyGate', 'TrialRuntime')) {
            $childLog = Join-Path $outputRoot ($scope + '/' + $check + '.log')
            $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                (Join-Path $PSScriptRoot ('Test-Cota' + $check + '.ps1')), '-LogPath', $childLog)
            if ($scope -eq 'usb') { $arguments += '-UsbBoardOnly' }
            $result = @(& $shell @arguments 2>&1)
            $code = $LASTEXITCODE
            if ($code -ne 0) {
                $lines.Add("FAIL $scope $check exit=$code log=$childLog")
                $result | Write-Output
                throw "USB qualification matrix failed: $scope/$check"
            }
            $lines.Add("PASS $scope $check log=$childLog")
            ++$passed
        }
    }

    # Reuse the actual inspector and generator to reject scope disagreement
    # and check that an explicit USB build cannot leak into a later full build.
    $tokens = $null; $errors = $null
    $ast = [Management.Automation.Language.Parser]::ParseFile(
        (Join-Path $PSScriptRoot 'Test-CotaNativeSecurityBuild.ps1'), [ref]$tokens, [ref]$errors)
    if ($errors.Count -ne 0) { throw 'Native build inspector parse failure.' }
    foreach ($name in @('Get-ConfigValues', 'Assert-NativeSecurityConfig')) {
        $definition = @($ast.FindAll({ param($node)
            $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq $name
        }, $true))
        if ($definition.Count -ne 1) { throw "Native inspector function missing: $name" }
        . ([scriptblock]::Create($definition[0].Extent.Text))
    }
    $source = Join-Path $project 'sdkconfig.telesky-esp32-s3'
    $overlay = Join-Path $project 'sdkconfig.cota-release.defaults'
    $inputHashes = @($source, $overlay | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash })
    $config = Join-Path $project ('.pio/config/sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
    $fullHash = ''
    foreach ($usb in @($false, $true, $false)) {
        & (Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1') `
            -SourceConfig $source -Overlay $overlay -Output $config -ProjectRoot $project `
            -CotaNativeSecurity -CotaImageCounter 2 -UsbBoardOnly:$usb | Out-Null
        $values = Get-ConfigValues $config
        Assert-NativeSecurityConfig $values 2 $false $usb
        $rejected = $false
        try { Assert-NativeSecurityConfig $values 2 $false (-not $usb) } catch { $rejected = $true }
        if (-not $rejected) { throw 'Native inspector accepted the opposite USB scope.' }
        if (-not $usb) {
            $hash = (Get-FileHash -LiteralPath $config -Algorithm SHA256).Hash
            if ($fullHash -ne '' -and $hash -ne $fullHash) { throw 'USB selection leaked into the default configuration.' }
            $fullHash = $hash
        }
    }
    $afterHashes = @($source, $overlay | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash })
    if (Compare-Object $inputHashes $afterHashes) { throw 'Configuration source changed during generation.' }
    $lines.Add('PASS native full/USB/full generation, default restoration, opposite-scope rejection and unchanged source inputs')
    $lines.Add("PASS matrix=$passed scope=desktop-only; physical battery/motion and native commissioning remain open")
    $lines.Add('EXIT: 0')
    $lines | Set-Content -LiteralPath $LogPath -Encoding utf8
    $lines | Write-Output
    exit 0
}
catch {
    $lines.Add('ERROR: ' + $_.Exception.Message)
    $lines.Add('EXIT: 1')
    $lines | Set-Content -LiteralPath $LogPath -Encoding utf8
    $lines | Write-Output
    exit 1
}
