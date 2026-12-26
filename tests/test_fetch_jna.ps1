#requires -Version 7.2
# Offline test: shadow both network and sleep, and never use the binding's real .deps.
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid())
$payload = [byte[]](80, 75, 3, 4, 7)
$sha256 = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($payload))
$sha512 = [Convert]::ToHexString([Security.Cryptography.SHA512]::HashData($payload))

function Start-Sleep($Seconds) { $trace.delays += $Seconds }
function Invoke-WebRequest($Uri, $TimeoutSec, $OperationTimeoutSeconds, $UserAgent) {
    if ($TimeoutSec -ne 45 -or $OperationTimeoutSeconds -ne 45) { throw 'Missing timeout control' }
    Invoke-FixtureRequest $Uri
}

function Invoke-FixtureRequest($Uri) {
    $trace.requests += $Uri
    $status = 0
    if ($Uri.EndsWith('/maven-metadata.xml')) {
        if ($case -eq 'no-stable') {
            return @{Content='<metadata><versioning><versions><version>8.0.0-RC1</version></versions></versioning></metadata>'}
        }
        if ($Fault -is [Exception]) { throw $Fault }
        if ($Fault -and (!$RetryAfter -or $trace.requests.Count -eq 1)) { $status = $Fault }
        if (!$status) {
            return @{Content='<metadata><versioning><versions><version>7.10.0</version><version>7.9.0</version><version>8.0.0-RC1</version></versions></versioning></metadata>'}
        }
    } elseif ($Uri -notmatch '/7\.10\.0/') { throw "Unexpected version: $Uri" }
    elseif ($Uri.EndsWith('.sha512')) {
        if ($case -eq 'invalid') { return @{Content='bad'} }
        if ($case -eq 'sha512') { return @{Content=$sha512} }
        $status = 404
    } elseif ($Uri.EndsWith('.sha256')) {
        if ($case -in 'upstream','mismatch','missing') { $status = 404 }
        elseif ($case -eq 'digest-retry' -and $trace.requests.Count -eq 3) { $status = 503 }
        else { return @{Content=[Text.Encoding]::UTF8.GetBytes("$sha256  jna.jar")} }
    } elseif ($Uri.EndsWith('/dist/jna.jar')) {
        if ($case -eq 'missing') { $status = 404 }
        elseif ($case -eq 'mismatch') { return @{Content=[byte[]](1,2,3)} }
        else { return @{Content=$payload} }
    } elseif ($Uri.EndsWith('/jna-7.10.0.jar')) {
        if ($case -eq 'jar-retry' -and $trace.requests.Count -eq 4) { $status = 503 }
        elseif ($case -eq 'bad-jar') { return @{Content=[byte[]](1,2,3)} }
        else { return @{Content=$payload} }
    } else { throw "Unexpected URL: $Uri" }
    $response = [System.Net.Http.HttpResponseMessage]::new([Net.HttpStatusCode]$status)
    if ($RetryAfter -and $status -eq 429) {
        $after = if ($RetryAfter -eq 'date') { [DateTimeOffset]::UtcNow.AddSeconds(20) }
                 else { [TimeSpan]::FromSeconds($RetryAfter) }
        $response.Headers.RetryAfter = [Net.Http.Headers.RetryConditionHeaderValue]::new($after)
    }
    throw [Microsoft.PowerShell.Commands.HttpResponseException]::new("HTTP $status", $response)
}

function Test-Fetch($case, $ExpectedRequests, $ExpectedDelays = '', $ExpectedError = '', $Fault = $null, $RetryAfter = $null) {
    $trace = @{requests=@(); delays=@()}
    $dir = Join-Path $root $case
    New-Item -ItemType Directory -Path "$dir/.deps" -Force | Out-Null
    Copy-Item "$PSScriptRoot/../bindings/java/fetch-jna.ps1" $dir
    $target = "$dir/.deps/jna.jar"
    if ($case -eq 'cached') { [IO.File]::WriteAllBytes($target, $payload) }
    elseif ($case -eq 'bad-jar') { [IO.File]::WriteAllText($target, 'invalid cache') }
    $message = ''
    try { & "$dir/fetch-jna.ps1" } catch { $message = $_.Exception.Message }
    if ($trace.requests.Count -ne $ExpectedRequests -or ($trace.delays -join ',') -notmatch "^($ExpectedDelays)$" -or $message -notlike $ExpectedError) {
        throw "${case}: requests=$($trace.requests.Count), delays=$($trace.delays), error=$message"
    }
    if (!$ExpectedError) {
        if ((Get-FileHash $target -Algorithm SHA256).Hash -ne $sha256) { throw "$case wrote incorrect bytes" }
    } elseif ($case -eq 'bad-jar') {
        if ([IO.File]::ReadAllText($target) -ne 'invalid cache') { throw 'Failed download overwrote previous file' }
    } elseif (Test-Path $target) { throw "$case published an unverified jar" }
    Write-Host "PASS $case"
}

Test-Fetch sha512 -ExpectedRequests 3
Test-Fetch cached -ExpectedRequests 3
Test-Fetch upstream -ExpectedRequests 5
Test-Fetch mismatch -ExpectedRequests 5 -ExpectedError 'JNA SHA256 verification failed'
Test-Fetch missing -ExpectedRequests 4 -ExpectedError 'HTTP 404'
Test-Fetch invalid -ExpectedRequests 2 -ExpectedError 'Invalid JNA SHA512 digest'
Test-Fetch bad-jar -ExpectedRequests 4 -ExpectedError 'JNA SHA256 verification failed'
Test-Fetch no-stable -ExpectedRequests 1 -ExpectedError 'No stable JNA version*'
Test-Fetch recover -ExpectedRequests 5 -ExpectedDelays '10' -Fault 429 -RetryAfter 10
Test-Fetch date -ExpectedRequests 5 -ExpectedDelays '19|20' -Fault 429 -RetryAfter date
Test-Fetch long -ExpectedRequests 1 -ExpectedError 'HTTP 429' -Fault 429 -RetryAfter 61
Test-Fetch permanent -ExpectedRequests 1 -ExpectedError 'HTTP 404' -Fault 404
Test-Fetch limited -ExpectedRequests 4 -ExpectedDelays '2,4,8' -ExpectedError 'HTTP 429' -Fault 429
Test-Fetch timeout -ExpectedRequests 4 -ExpectedDelays '2,4,8' -ExpectedError '?*' -Fault ([System.Threading.Tasks.TaskCanceledException]::new())
Test-Fetch read-timeout -ExpectedRequests 4 -ExpectedDelays '2,4,8' -ExpectedError 'read timed out' -Fault ([TimeoutException]::new('read timed out'))
Test-Fetch local-io -ExpectedRequests 1 -ExpectedError 'unrelated IO' -Fault ([IO.IOException]::new('unrelated IO'))
if ('System.Net.Http.HttpIOException' -as [type]) {
    Test-Fetch truncated -ExpectedRequests 4 -ExpectedDelays '2,4,8' -ExpectedError 'truncated*' -Fault ([Net.Http.HttpIOException]::new([Net.Http.HttpRequestError]::ResponseEnded, 'truncated'))
}
Test-Fetch digest-retry -ExpectedRequests 5 -ExpectedDelays '2'
Test-Fetch jar-retry -ExpectedRequests 5 -ExpectedDelays '2'

# Simulate the older cmdlet signature. Advanced binding rejects unknown named
# parameters instead of silently collecting them in $args.
& {
    function Invoke-WebRequest {
        [CmdletBinding()]
        param($Uri, $TimeoutSec, $UserAgent)
        if ($TimeoutSec -ne 45) { throw 'Missing legacy connection timeout' }
        Invoke-FixtureRequest $Uri
    }
    Test-Fetch legacy-success -ExpectedRequests 4
    Test-Fetch legacy-retry -ExpectedRequests 5 -ExpectedDelays '10' -Fault 429 -RetryAfter 10
}
