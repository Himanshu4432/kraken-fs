Param(
    [switch]$RunTests,
    [switch]$RunBenchmarks
)

& "$PSScriptRoot/windows-client/scripts/build.ps1" -RunTests:$RunTests -RunBenchmarks:$RunBenchmarks
