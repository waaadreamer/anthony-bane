param(
    [switch]$Portable
)
$ErrorActionPreference = 'Stop'
$deployDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$modRoot = Split-Path -Parent $deployDir
$repoRoot = Split-Path -Parent $modRoot
$buildDir = Join-Path $repoRoot "build"
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$gpp = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter "g++.exe" -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $gpp) {
    $gpp = (Get-Command g++ -ErrorAction Stop).Source
}
Write-Host "Using g++: $gpp"
& $gpp --version | Select-Object -First 1

$src = Join-Path $repoRoot "cpp\src\coop_env_c_api.cpp"
$inc = Join-Path $repoRoot "cpp\include"
$out = Join-Path $buildDir "sts2_coop_env.dll"

$simdFlags = @("-mavx2", "-mfma")
if (-not $Portable) {
    $probe256 = & $gpp -march=native -dM -E -x c++ NUL 2>$null | Select-String "__AVXVNNI__"
    if ($probe256) { $simdFlags += "-mavxvnni" }
}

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
