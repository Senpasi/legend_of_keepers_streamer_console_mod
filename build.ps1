param(
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$buildDir = Join-Path $PSScriptRoot "build"

if ($Clean -and (Test-Path $buildDir)) {
    Remove-Item -Recurse -Force $buildDir
}

# Configure — только если build/ ещё не сконфигурирован.
# -A Win32 обязателен: игра 32-битная, дефолтный MSVC-генератор дал бы x64.
if (-not (Test-Path (Join-Path $buildDir "CMakeCache.txt"))) {
    cmake -S $PSScriptRoot -B $buildDir -A Win32
}

cmake --build $buildDir --config Release --target version
