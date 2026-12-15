param(
    [string]$Checkpoint = "",
    [string]$HostAddr = "127.0.0.1",
    [int]$Port = 28766,
    [int]$GuestPort = 28765,
    [string]$Device = "auto"
)
$ErrorActionPreference = 'Stop'
$deployDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = Split-Path -Parent (Split-Path -Parent $deployDir)

$py = Join-Path $repoRoot ".venv_coop\Scripts\python.exe"
if (-not (Test-Path $py)) {
    $py = (Get-Command python -ErrorAction Stop).Source
}

if ([string]::IsNullOrWhiteSpace($Checkpoint)) {
    $cand = Get-ChildItem (Join-Path $repoRoot "checkpoints") -Filter "coop_2p*.pt" -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $cand) {
        throw "No coop_2p*.pt checkpoint found in $repoRoot\checkpoints\. Download coop_2p_a10_v1_iter250_140m_ema.pt first."
    }
    $Checkpoint = $cand.FullName
}

$coopDll = Join-Path $repoRoot "build\sts2_coop_env.dll"
if (-not (Test-Path $coopDll)) {
    Write-Host "Building missing $coopDll..."
    & (Join-Path $deployDir "build_coop_env_win.ps1")
}

# Print local LAN IPv4 addresses for Guest PC configuration
$ips = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -notlike "127.*" -and $_.IPAddress -notlike "169.254.*" -and $_.IPAddress -notlike "198.18.*" -and $_.PrefixOrigin -ne "WellKnown" } |
    Select-Object -ExpandProperty IPAddress -Unique

Write-Host "============================================================" -ForegroundColor Cyan
Write-Host "  STS2 2P Co-op AI Host Inference Server (STSN-2P 140M)" -ForegroundColor Cyan
Write-Host "============================================================" -ForegroundColor Cyan
Write-Host "Python    : $py"
Write-Host "Checkpoint: $Checkpoint"
Write-Host "Device    : $Device"
Write-Host "Local RPC : ${HostAddr}:${Port}  (Host MOD connects here automatically)"
Write-Host "Guest Port: TCP ${GuestPort}     (Host MOD listens here for Guest PC)"
if ($ips) {
    Write-Host ""
    Write-Host "Guest PC coop_config.json (place next to Sts2CombatAI.dll on Guest):" -ForegroundColor Yellow
    $firstIp = ($ips | Select-Object -First 1)
    Write-Host ("  { `"enabled`": true, `"role`": `"guest`", `"host_address`": `"$firstIp`", `"port`": $GuestPort }") -ForegroundColor Green
    if ($ips.Count -gt 1) {
        Write-Host ("  All detected LAN/VPN IPs: " + ($ips -join ", "))
    }
}
Write-Host "============================================================" -ForegroundColor Cyan

$env:PYTHONPATH = Join-Path $repoRoot "python"
& $py -m sts2.eval.coop_live_server --ckpt $Checkpoint --host $HostAddr --port $Port --device $Device
