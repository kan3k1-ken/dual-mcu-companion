function Read-CotaPairPublicConfig([string]$Path) {
    $ErrorActionPreference = 'Stop'
    if ([string]::IsNullOrWhiteSpace($Path)) { return $null }
    $file = Get-Item -LiteralPath $Path -ErrorAction Stop
    if ($file.PSIsContainer -or $file.Length -gt 4096 -or
        ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw 'Pair input must be one bounded public JSON file.'
    }
    $text = [IO.File]::ReadAllText($file.FullName)
    # Enumerate raw names to reject duplicates before PowerShell conversion.
    $document = [System.Text.Json.JsonDocument]::Parse($text)
    try {
        $properties = @($document.RootElement.EnumerateObject() | ForEach-Object { $_.Name })
        $expected = @('schemaVersion','generation','s3Mac','u5Uid','keyId','hostRecipientPoint','bindingSha256')
        if ($properties.Count -ne $expected.Count -or @($properties | Sort-Object -Unique).Count -ne $expected.Count -or
            @($properties | Where-Object { $_ -cnotin $expected }).Count) { throw 'Pair input must contain exactly the public schema.' }
    } finally { $document.Dispose() }
    $value = $text | ConvertFrom-Json
    if ($value.schemaVersion -isnot [long] -or $value.schemaVersion -ne 1 -or
        $value.generation -isnot [long] -or $value.generation -lt 1 -or $value.generation -gt [uint32]::MaxValue) {
        throw 'Pair public schema or generation is invalid.'
    }
    foreach ($entry in @(@('s3Mac',12),@('u5Uid',24),@('keyId',16),@('bindingSha256',64),@('hostRecipientPoint',130))) {
        $field = $value.($entry[0])
        if ($field -isnot [string] -or $field -cnotmatch ('^[0-9a-f]{' + $entry[1] + '}$')) {
            throw 'Pair public field encoding is invalid.'
        }
    }
    if ($value.s3Mac -eq ('0' * 12) -or $value.s3Mac -eq ('f' * 12) -or
        ([Convert]::FromHexString($value.s3Mac)[0] -band 1) -ne 0 -or
        $value.u5Uid -eq ('0' * 24) -or $value.keyId -eq ('0' * 16)) {
        throw 'Pair board identities and key identifier must be valid and nonzero.'
    }
    if (-not $value.hostRecipientPoint.StartsWith('04')) { throw 'Pair recipient must be an uncompressed P256 public point.' }
    $point = [Convert]::FromHexString($value.hostRecipientPoint)
    $parameters = [Security.Cryptography.ECParameters]::new()
    $parameters.Curve = [Security.Cryptography.ECCurve+NamedCurves]::nistP256
    $q = [Security.Cryptography.ECPoint]::new()
    $q.X = [byte[]]$point[1..32]; $q.Y = [byte[]]$point[33..64]; $parameters.Q = $q
    $validator = [Security.Cryptography.ECDsa]::Create($parameters)
    $validator.Dispose()
    $binding = [Collections.Generic.List[byte]]::new()
    $binding.AddRange([Text.Encoding]::ASCII.GetBytes("COTA-PAIR-COMMISSION-BINDING-V1`0"))
    $generation = [BitConverter]::GetBytes([uint32]$value.generation)
    if (-not [BitConverter]::IsLittleEndian) { [Array]::Reverse($generation) }
    $binding.AddRange($generation)
    foreach ($field in @('s3Mac','u5Uid','keyId','hostRecipientPoint')) { $binding.AddRange([Convert]::FromHexString($value.$field)) }
    $actual = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($binding.ToArray())).ToLowerInvariant()
    if ($actual -cne $value.bindingSha256) { throw 'Pair public recipient binding mismatch.' }
    return $value
}

function Get-CotaPairPublicSettings($Public) {
    $settings = [ordered]@{
        COMPANION_COTA_PAIR_PROVISION = if ($null -ne $Public) { 'y' } else { '<unset>' }
        COMPANION_COTA_PAIR_GENERATION = if ($null -ne $Public) { '0x{0:x}' -f [uint32]$Public.generation } else { '0x0' }
    }
    foreach ($entry in @(@('HOST_PUBLIC','hostRecipientPoint'),@('BINDING','bindingSha256'),
        @('KEY_ID','keyId'),@('S3_MAC','s3Mac'),@('U5_UID','u5Uid'))) {
        $settings['COMPANION_COTA_PAIR_' + $entry[0]] = if ($null -ne $Public) { '"' + $Public.($entry[1]) + '"' } else { '""' }
    }
    return $settings
}
