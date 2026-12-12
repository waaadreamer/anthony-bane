param(
    [switch]$Portable
)
$ErrorActionPreference = 'Stop'
$deployDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$modRoot = Split-Path -Parent $deployDir
$repoRoot = Split-Path -Parent $modRoot
$nativeRoot = Join-Path $modRoot "native"
$buildDir = Join-Path $nativeRoot "build"
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

# Auto-locate modern 64-bit WinLibs g++ (or fallback to PATH g++)
$gpp = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter "g++.exe" -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $gpp) {
    $gpp = (Get-Command g++ -ErrorAction Stop).Source
}
Write-Host "Using g++: $gpp"
& $gpp --version | Select-Object -First 1

$src = Join-Path $nativeRoot "src\live_sync_c_api.cpp"
$inc = Join-Path $repoRoot "cpp\include"
$out = Join-Path $buildDir "sts2_mcts.dll"

# Auto-enable hardware AVX-VNNI on supported local CPUs (e.g. Intel 12th-14th gen / AMD Zen 4+) unless -Portable is passed.
$simdFlags = @("-mavx2", "-mfma")
if (-not $Portable) {
    $probe = & $gpp -march=native -dM -E -x c++ NUL 2>$null | Select-String "__AVXVNNI__"
    if ($probe) {
        $simdFlags += "-mavxvnni"
        Write-Host "CPU supports AVX-VNNI: enabling -mavxvnni (~1.5x faster INT8 inference)"
    }
}

# Static-linked C++20 AVX2/FMA(/AVX-VNNI) build (zero external DLL dependencies)
& $gpp -O3 @simdFlags -std=c++20 -shared -DSTS2_BUILDING_DLL `
    -I $inc `
    $src -o $out `
    -static-libgcc -static-libstdc++ `
    "-Wl,-Bstatic" -lstdc++ -lgcc -lwinpthread "-Wl,-Bdynamic"

if ($LASTEXITCODE -ne 0) {
    throw "g++ compilation failed with exit code $LASTEXITCODE"
}

Write-Host "Built successfully: $out"
Get-Item $out | Select-Object Name, Length, LastWriteTime
