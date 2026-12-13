[CmdletBinding()]
param(
    [string]$SourcePath = (Join-Path $PSScriptRoot '..\target\xiaozhi_websocket_target.c')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $SourcePath -PathType Leaf)) {
    throw "Missing Xiaozhi WebSocket target source: $SourcePath"
}

$source = Get-Content -LiteralPath $SourcePath -Raw
$requiredPatterns = @(
    'MCP envelope received',
    'MCP envelope rejected: payload is not an object',
    'MCP envelope rejected before dispatch',
    'MCP notification received',
    'MCP request received method=initialize',
    'MCP request received method=tools/list',
    'MCP request received method=tools/call',
    'MCP request ignored unsupported method'
)

foreach ($pattern in $requiredPatterns) {
    if ($source -notmatch [regex]::Escape($pattern)) {
        throw "Missing MCP protocol telemetry marker: $pattern"
    }
}

foreach ($marker in $requiredPatterns) {
    $line = [regex]::Match(
        $source,
        'ESP_LOG[IEW]\s*\([^\r\n]*' + [regex]::Escape($marker) + '[^\r\n]*\)')
    if (-not $line.Success) {
        throw "MCP telemetry marker is not emitted through ESP_LOG: $marker"
    }
    if ($line.Value -match '%s|%\.\*s|,\s*(payload|tool_name|method)\s*[,)]]') {
        throw "MCP telemetry marker logs server-controlled content: $marker"
    }
}

Write-Output 'PASS: Xiaozhi MCP telemetry records safe protocol milestones without raw server data.'
