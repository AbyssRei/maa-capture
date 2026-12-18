# Run from the repository root after building the ABI 4 binding tests.
param(
    [Parameter(Mandatory)][string]$NativeDir,
    [string]$JavaClasses = 'bindings/java/build-classes',
    [string]$Jna = 'bindings/java/.deps/jna.jar'
)
$ErrorActionPreference = 'Stop'
$native = (Resolve-Path $NativeDir).Path
$env:MAA_WS_ABI3_LIB = (Resolve-Path (Join-Path $native 'maa-capture.dll')).Path
$env:MAA_WS_LIB = $env:MAA_WS_ABI3_LIB
$env:PATH = "$native;$env:PATH"
$env:PYTHONPATH = (Resolve-Path bindings/python/src).Path
$env:CGO_ENABLED = '1'

# Use fresh processes. A missing DLL, crash, or unrelated error is not a rejection.
python bindings/python/tests/test_old_library.py $env:MAA_WS_ABI3_LIB
if ($LASTEXITCODE) { throw 'Python ABI 3 rejection failed' }
node bindings/nodejs/test-abi3.js
if ($LASTEXITCODE) { throw 'Node ABI 3 rejection failed' }
dotnet run --no-build --project bindings/csharp/test/test.csproj -- --reject-abi3
if ($LASTEXITCODE) { throw 'C# ABI 3 rejection failed' }
java --enable-native-access=ALL-UNNAMED "-Djna.library.path=$native" -cp "$JavaClasses;$Jna" maa.capture.Sample --reject-abi3
if ($LASTEXITCODE) { throw 'Java ABI 3 rejection failed' }
cargo run --locked --manifest-path bindings/rust/Cargo.toml --example demo -- --reject-abi3
if ($LASTEXITCODE) { throw 'Rust ABI 3 rejection failed' }
go -C bindings/golang run ./test --reject-abi3
if ($LASTEXITCODE) { throw 'Go ABI 3 rejection failed' }
