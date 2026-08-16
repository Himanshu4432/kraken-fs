Param(
    [switch]$RunTests,
    [switch]$RunBenchmarks,
    [string]$BuildType = "Release"
)

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$ClientDir = Split-Path -Parent $ScriptDir
$BinDir = Join-Path $ClientDir "bin"

if (-not (Test-Path $BinDir)) {
    New-Item -ItemType Directory -Path $BinDir | Out-Null
}

Write-Host "========================================================" -ForegroundColor Cyan
Write-Host " Building KrakenFS Windows Client (C++20)..." -ForegroundColor Cyan
Write-Host "========================================================" -ForegroundColor Cyan

$Includes = @(
    "-I$ClientDir/include",
    "-I$ClientDir/third_party/sqlite"
)

$CommonFlags = @(
    "-std=c++20",
    "-O3",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWINVER=0x0A00",
    "-D_WIN32_WINNT=0x0A00",
    "-DNOMINMAX",
    "-DWIN32_LEAN_AND_MEAN"
)

$Libs = @(
    "-lcrypt32",
    "-lwinhttp",
    "-ladvapi32",
    "-luser32",
    "-lshell32",
    "-lole32",
    "-loleaut32",
    "-lpsapi"
)

$SqliteSource = "$ClientDir/third_party/sqlite/sqlite3.c"
$CoreSources = @(
    "$ClientDir/src/core/types.cpp",
    "$ClientDir/src/core/logger.cpp",
    "$ClientDir/src/core/path_utils.cpp",
    "$ClientDir/src/core/crypto_utils.cpp",
    "$ClientDir/src/security/dpapi_vault.cpp",
    "$ClientDir/src/network/http_client.cpp",
    "$ClientDir/src/storage/metadata_store.cpp",
    "$ClientDir/src/transfer/transfer_engine.cpp",
    "$ClientDir/src/cfapi/cf_sync_root.cpp",
    "$ClientDir/src/cfapi/placeholder_manager.cpp",
    "$ClientDir/src/hydration/hydration_engine.cpp",
    "$ClientDir/src/service/service_manager.cpp",
    "$ClientDir/src/service/sync_daemon.cpp",
    "$ClientDir/src/telemetry/etw_provider.cpp",
    "$ClientDir/src/neural_cache/sequence_recorder.cpp",
    "$ClientDir/src/neural_cache/neural_cache.cpp",
    "$ClientDir/src/neural_cache/prefetch_worker.cpp"
)

$MainSource = "$ClientDir/src/main.cpp"

Write-Host "Compiling kraken_service.exe..." -ForegroundColor Yellow
$ServiceOut = Join-Path $BinDir "kraken_service.exe"
& g++ @CommonFlags @Includes $SqliteSource @CoreSources $MainSource -o $ServiceOut @Libs
if ($LASTEXITCODE -ne 0) {
    Write-Error "Failed to compile kraken_service.exe"
}
Write-Host "-> Created: $ServiceOut" -ForegroundColor Green

Write-Host "Compiling kraken_tests.exe..." -ForegroundColor Yellow
$TestSources = @(
    "$ClientDir/tests/main_test.cpp",
    "$ClientDir/tests/test_crypto.cpp",
    "$ClientDir/tests/test_dpapi.cpp",
    "$ClientDir/tests/test_metadata.cpp",
    "$ClientDir/tests/test_transfer.cpp",
    "$ClientDir/tests/test_cfapi.cpp",
    "$ClientDir/tests/test_neural_cache.cpp",
    "$ClientDir/tests/test_fault_injection.cpp"
)
$TestOut = Join-Path $BinDir "kraken_tests.exe"
& g++ @CommonFlags @Includes "-I$ClientDir/tests" $SqliteSource @CoreSources @TestSources -o $TestOut @Libs
if ($LASTEXITCODE -ne 0) {
    Write-Error "Failed to compile kraken_tests.exe"
}
Write-Host "-> Created: $TestOut" -ForegroundColor Green

Write-Host "Compiling kraken_benchmarks.exe..." -ForegroundColor Yellow
$BenchSources = @(
    "$ClientDir/benchmarks/main_benchmarks.cpp",
    "$ClientDir/benchmarks/bench_latency.cpp",
    "$ClientDir/benchmarks/bench_throughput.cpp",
    "$ClientDir/benchmarks/bench_neural_cache.cpp"
)
$BenchOut = Join-Path $BinDir "kraken_benchmarks.exe"
& g++ @CommonFlags @Includes "-I$ClientDir/benchmarks" $SqliteSource @CoreSources @BenchSources -o $BenchOut @Libs
if ($LASTEXITCODE -ne 0) {
    Write-Error "Failed to compile kraken_benchmarks.exe"
}
Write-Host "-> Created: $BenchOut" -ForegroundColor Green

if ($RunTests) {
    Write-Host "`nRunning Test Suite..." -ForegroundColor Cyan
    & $TestOut
}

if ($RunBenchmarks) {
    Write-Host "`nRunning Benchmarks..." -ForegroundColor Cyan
    & $BenchOut
}

Write-Host "`nBuild completed successfully!" -ForegroundColor Green
