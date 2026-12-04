param([string]$Compiler = "", [switch]$Debug)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $Compiler) {
    $found = Get-Command g++ -ErrorAction SilentlyContinue
    if ($found) { $Compiler = $found.Source }
    else { throw 'C++17 compiler (g++) not found. Pass -Compiler <path-to-g++>.' }
}
$outDir = Join-Path $root 'build'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$common = @('-std=c++17', '-Wall', '-Wextra', '-Wpedantic', '-I', (Join-Path $root 'include'))
if ($Debug) { $common += @('-O0', '-g', '-D_GLIBCXX_ASSERTIONS') }
else { $common += @('-O2') }
$common += @('-static', '-static-libgcc', '-static-libstdc++')

$playerSrc = @(
    'src/rules.cpp', 'src/belief.cpp', 'src/observation.cpp',
    'src/layout.cpp', 'src/protocol.cpp', 'src/strategy.cpp', 'src/main.cpp'
) | ForEach-Object { Join-Path $root $_ }

$refereeSrc = @(
    'src/rules.cpp', 'src/referee.cpp', 'tools/referee_main.cpp'
) | ForEach-Object { Join-Path $root $_ }

$testSrc = @(
    'src/rules.cpp', 'src/referee.cpp', 'src/belief.cpp', 'src/observation.cpp',
    'src/layout.cpp', 'src/protocol.cpp', 'src/strategy.cpp', 'tests/framework_tests.cpp'
) | ForEach-Object { Join-Path $root $_ }

& $Compiler @common @playerSrc  '-o' (Join-Path $outDir 'junqi_player.exe')
if ($LASTEXITCODE -ne 0) { throw 'Failed to build junqi_player.exe' }

& $Compiler @common @refereeSrc '-o' (Join-Path $outDir 'junqi_referee.exe')
if ($LASTEXITCODE -ne 0) { throw 'Failed to build junqi_referee.exe' }

& $Compiler @common @testSrc    '-o' (Join-Path $outDir 'junqi_tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Failed to build junqi_tests.exe' }

Copy-Item -Force (Join-Path $root 'config/default.ini') (Join-Path $outDir 'player.ini')
Write-Output "Built junqi_player.exe, junqi_referee.exe, and junqi_tests.exe in $outDir"
