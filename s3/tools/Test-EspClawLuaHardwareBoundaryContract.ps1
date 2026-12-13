[CmdletBinding()]
param(
    [string]$AdapterSourcePath = (Join-Path $PSScriptRoot '..\target\espclaw_official_adapter.c'),
    [string]$PolicySourcePath = (Join-Path $PSScriptRoot '..\app\espclaw_provider_policy.c'),
    [string]$RuntimeSourcePath = (Join-Path $PSScriptRoot '..\components\cap_lua\src\cap_lua_runtime.c'),
    [string]$LuaSourcePath = (Join-Path $PSScriptRoot '..\components\cap_lua\src\cap_lua.c')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$adapter = Get-Content -LiteralPath $AdapterSourcePath -Raw
$policy = Get-Content -LiteralPath $PolicySourcePath -Raw
$runtime = Get-Content -LiteralPath $RuntimeSourcePath -Raw
$lua = Get-Content -LiteralPath $LuaSourcePath -Raw

if ($adapter -notmatch 'companion_s3_espclaw_provider_policy_apply_lua_modules') {
    throw 'Official adapter does not enforce the application Lua module policy.'
}
foreach ($allowed in @('delay', 'image', 'json', 'system', 'thread')) {
    if ($policy -notmatch ('"' + [regex]::Escape($allowed) + '"')) {
        throw "Hardware-independent Lua module is not preserved: $allowed"
    }
}
foreach ($denied in @('gpio', 'i2c', 'uart', 'adc', 'mcpwm', 'rmt', 'board_manager',
        'capability', 'event_publisher', 'storage')) {
    if ($policy -notmatch ('"' + [regex]::Escape($denied) + '"')) {
        throw "Direct hardware Lua module is not explicitly classified: $denied"
    }
}

if ($runtime -notmatch 'cap_lua_restrict_standard_libraries\s*\(L\)') {
    throw 'Lua runtime does not apply its standard-library restriction after initialization.'
}
if ($runtime -notmatch 'luaL_openlibs\s*\(L\)[\s\S]*cap_lua_add_script_dir_to_package_path\s*\(L,\s*path\)[\s\S]*cap_lua_restrict_standard_libraries\s*\(L\)') {
    throw 'Lua restrictions are not applied after builtin module and package-path setup.'
}
foreach ($global in @('io', 'dofile', 'loadfile', 'package')) {
    if ($runtime -notmatch ('cap_lua_remove_global(?:_and_loaded)?\s*\(L,\s*"' + [regex]::Escape($global) + '"\s*\)')) {
        throw "Lua runtime does not remove unsafe global surface: $global"
    }
}
foreach ($osEntry in @('execute', 'exit', 'getenv', 'remove', 'rename', 'setlocale', 'tmpname')) {
    if ($runtime -notmatch ('"' + [regex]::Escape($osEntry) + '"')) {
        throw "Lua runtime does not remove unsafe os entry: $osEntry"
    }
}
foreach ($safeOsEntry in @('clock', 'date', 'difftime', 'time')) {
    if ($runtime -notmatch ('"' + [regex]::Escape($safeOsEntry) + '"')) {
        throw "Lua runtime does not preserve read-only os entry: $safeOsEntry"
    }
}
if ($runtime -notmatch 'LUA_LOADED_TABLE') {
    throw 'Lua runtime does not remove hidden library aliases from package.loaded.'
}
if ($runtime -notmatch 'cap_lua_restrict_debug_library') {
    throw 'Lua runtime does not reduce the debug library to traceback-only access.'
}
if ($runtime -match 'cap_lua_remove_global(?:_and_loaded)?\s*\(L,\s*"require"\s*\)') {
    throw 'Lua runtime removes require(), breaking hardware-independent builtin libraries.'
}
if ($runtime -match 'current_path\s*=\s*lua_tostring|current_path\s*\?\s*current_path') {
    throw 'Lua require() still inherits the unrestricted default relative package path.'
}
if ($runtime -notmatch "Do not append Lua's default relative search path") {
    throw 'Lua require() does not document its sandboxed package search boundary.'
}
foreach ($imageEntry in @('load_file', 'save_file')) {
    if ($runtime -notmatch ('cap_lua_remove_module_field\s*\(L,\s*"image"\s*,\s*"' +
            [regex]::Escape($imageEntry) + '"\s*\)')) {
        throw "Lua runtime does not remove image filesystem bypass: $imageEntry"
    }
}
foreach ($imageEntry in @('convert', 'resize')) {
    if ($runtime -match ('cap_lua_remove_module_field\s*\(L,\s*"image"\s*,\s*"' +
            [regex]::Escape($imageEntry) + '"\s*\)')) {
        throw "Lua runtime removes hardware-independent image operation: $imageEntry"
    }
}
if ($lua -notmatch '#include\s+"claw_paths\.h"') {
    throw 'Lua script path validation does not use the published ESP-Claw sandbox roots.'
}
foreach ($root in @('CLAW_PATH_DATA', 'CLAW_PATH_SYSTEM')) {
    if ($lua -notmatch ('cap_lua_path_is_under_root\s*\(\s*path\s*,\s*' + $root + '\s*\)')) {
        throw "Lua script path validation does not admit published root: $root"
    }
}
if ($lua -notmatch 'cap_lua_path_is_under_root[\s\S]*claw_paths_get\s*\(\s*root\s*\)') {
    throw 'Lua script root helper does not resolve the published claw_paths root.'
}
if (-not $lua.Contains("base[1] == '\0'")) {
    throw 'Lua script root helper does not reject a broad filesystem-root publication.'
}
if ($lua -match 'script root is no\s*longer enforced|mount point is unrestricted') {
    throw 'Lua script path validation still declares unrestricted mount-point execution.'
}

Write-Output 'PASS: general Lua remains available while direct hardware and unsafe standard-library filesystem/process surfaces are removed.'
