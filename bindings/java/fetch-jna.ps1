#requires -Version 7.2
$ErrorActionPreference = 'Stop'

function Get-JnaResponse([string]$Url, [switch]$OptionalDigest) {
    # PowerShell 7.4+ separates connection timeout from response read inactivity.
    $timeouts = @{ TimeoutSec = 45 }
    if ((Get-Command Invoke-WebRequest).Parameters.ContainsKey('OperationTimeoutSeconds')) {
        $timeouts.OperationTimeoutSeconds = 45
    }
    for ($attempt = 1; $attempt -le 4; $attempt++) {
        try {
            return Invoke-WebRequest -Uri $Url @timeouts -UserAgent 'Java dependency fetcher'
        } catch {
            $response = $_.Exception.Response
            $status = [int]$response.StatusCode
            if ($OptionalDigest -and $status -eq 404) { return $null }
            $transient = $status -in 408, 429, 500, 502, 503, 504
            if (!$status) {
                # HttpIOException is only defined on .NET 8+. Never retry arbitrary file I/O.
                for ($cause = $_.Exception; $cause; $cause = $cause.InnerException) {
                    if ($cause -is [System.Net.Http.HttpRequestException] -or
                        $cause -is [System.OperationCanceledException] -or
                        $cause -is [System.TimeoutException] -or
                        $cause -is [System.Net.Sockets.SocketException] -or
                        $cause.GetType().FullName -eq 'System.Net.Http.HttpIOException') {
                        $transient = $true
                        break
                    }
                }
            }
            if (!$transient -or $attempt -eq 4) { throw }
            $delay = [Math]::Pow(2, $attempt)
            $retryAfter = $response.Headers.RetryAfter
            if ($retryAfter) {
                $seconds = if ($retryAfter.Date) {
                    ($retryAfter.Date - [DateTimeOffset]::UtcNow).TotalSeconds
                } else { $retryAfter.Delta.TotalSeconds }
                if ($seconds -gt 60) { throw }
                $delay = [Math]::Max($delay, [Math]::Ceiling($seconds))
            }
            Write-Host "JNA request $attempt failed (status $status); retrying in $delay s"
            Start-Sleep -Seconds $delay
        }
    }
}

function Get-JnaText($Response) {
    if ($Response.Content -is [byte[]]) { return [Text.Encoding]::UTF8.GetString($Response.Content) }
    return $Response.Content
}

$repository = 'https://repo.maven.apache.org/maven2/net/java/dev/jna/jna'
[xml]$metadata = Get-JnaText (Get-JnaResponse "$repository/maven-metadata.xml")
$version = $metadata.metadata.versioning.versions.version |
    Where-Object { $_ -match '^[0-9]+\.[0-9]+\.[0-9]+$' } |
    Sort-Object { [version]$_ } -Descending | Select-Object -First 1
if (!$version) { throw 'No stable JNA version in Maven metadata' }
$url = "$repository/$version/jna-$version.jar"
$expected = $null
foreach ($algorithm in 'SHA512', 'SHA256') {
    $digest = Get-JnaResponse "$url.$($algorithm.ToLowerInvariant())" -OptionalDigest
    if (!$digest) { continue }
    $expected = ((Get-JnaText $digest).Trim() -split '\s+')[0]
    $length = if ($algorithm -eq 'SHA512') { 128 } else { 64 }
    if ($expected.Length -ne $length -or $expected -notmatch '^[a-f0-9]+$') { throw "Invalid JNA $algorithm digest" }
    break
}
if (!$expected) {
    # Some JNA releases only publish SHA-1 on Central. Require identical upstream bytes instead.
    Write-Host "JNA $version has no Maven SHA-512/256 sidecars; verifying SHA-256 against the upstream release"
    $algorithm = 'SHA256'
    $upstream = Get-JnaResponse "https://raw.githubusercontent.com/java-native-access/jna/$version/dist/jna.jar"
    if ($upstream.Content -isnot [byte[]] -or !$upstream.Content.Length) { throw 'Invalid upstream JNA jar' }
    $expected = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($upstream.Content))
}

$destination = Join-Path $PSScriptRoot '.deps'
$jar = Join-Path $destination 'jna.jar'
if ((Test-Path -LiteralPath $jar -PathType Leaf) -and (Get-FileHash -LiteralPath $jar -Algorithm $algorithm).Hash -eq $expected) {
    Write-Host "JNA $version verified locally ($algorithm) -> $jar"
    return
}
$bytes = (Get-JnaResponse $url).Content
if ($bytes -isnot [byte[]] -or !$bytes.Length) { throw 'Invalid Maven JNA jar' }
$stream = [IO.MemoryStream]::new($bytes, $false)
try { $actual = (Get-FileHash -InputStream $stream -Algorithm $algorithm).Hash } finally { $stream.Dispose() }
if ($actual -ne $expected) { throw "JNA $algorithm verification failed" }
New-Item -ItemType Directory -Force -Path $destination | Out-Null
[IO.File]::WriteAllBytes($jar, $bytes)
Write-Host "JNA $version ($algorithm) -> $jar"
