<#
.SYNOPSIS
  PrismQuanta Ecosystem Bootstrap & Installer (Native Windows — no WSL).

.DESCRIPTION
  Can be run directly on a fresh Windows machine from PowerShell:
    irm https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.ps1 | iex

  Or with options:
    & ([scriptblock]::Create((irm https://raw.githubusercontent.com/drtamarojgreen/prismquanta/main/install.ps1))) -InstallCore
#>
[CmdletBinding()]
param(
    [string]$Workspace = "",
    [string]$QuantaHome = (Join-Path $env:USERPROFILE ".quanta"),
    [string]$BinDir = "",
    [string]$OrgUrl = "https://github.com/drtamarojgreen",
    [string]$Ref = "main",
    [string]$Projects = "",
    [switch]$CloneOnly,
    [switch]$NoClone,
    [switch]$Update,
    [switch]$InstallCore,
    [switch]$NoPath,
    [switch]$DryRun,
    [int]$Jobs = 0
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($BinDir)) {
    $BinDir = Join-Path $QuantaHome "bin"
}

if ([string]::IsNullOrWhiteSpace($Workspace)) {
    if ($PSScriptRoot -and (Test-Path (Join-Path $PSScriptRoot "installer\CMakeLists.txt"))) {
        $Workspace = Split-Path -Parent $PSScriptRoot
    } elseif (Test-Path ".\installer\CMakeLists.txt") {
        $Workspace = Split-Path -Parent (Get-Location).Path
    } else {
        $Workspace = Join-Path $QuantaHome "src"
    }
}

$WindowsQuantaRepos = @(
    "quanta_alarma",
    "quanta_cerebra",
    "quanta_cogno",
    "quanta_dorsa",
    "quanta_ethos",
    "quanta_glia",
    "quanta_haba",
    "quanta_memora",
    "quanta_occipita",
    "quanta_pie",
    "quanta_pulsa",
    "quanta_quilida",
    "quanta_retina",
    "quanta_serene",
    "quanta_tissu"
)

function Clone-OrUpdateRepo {
    param([string]$RepoName, [string]$Branch = "")
    $targetDir = Join-Path $Workspace $RepoName
    $repoUrl = "$OrgUrl/$RepoName.git"
    if (Test-Path (Join-Path $targetDir ".git")) {
        if ($Update) {
            Write-Host "[info] Updating $RepoName..." -ForegroundColor Cyan
            git -C $targetDir pull --ff-only
        } else {
            Write-Host "[ok] $RepoName already present at $targetDir" -ForegroundColor Green
        }
        return
    }
    Write-Host "[info] Cloning $RepoName -> $targetDir..." -ForegroundColor Cyan
    if (-not [string]::IsNullOrWhiteSpace($Branch)) {
        git clone --depth 1 --branch $Branch $repoUrl $targetDir
    } else {
        git clone --depth 1 $repoUrl $targetDir
    }
    if ($LASTEXITCODE -ne 0) { throw "Failed to clone $repoUrl" }
}

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw "git is required. Install Git for Windows (winget install Git.Git) and retry."
}

New-Item -ItemType Directory -Force -Path $Workspace | Out-Null
Write-Host "[info] Workspace root: $Workspace" -ForegroundColor Cyan
Write-Host "[info] Install bin dir: $BinDir" -ForegroundColor Cyan

Clone-OrUpdateRepo -RepoName "prismquanta" -Branch $Ref

if (-not $NoClone) {
    $toClone = if (-not [string]::IsNullOrWhiteSpace($Projects)) {
        $Projects -split "," | ForEach-Object { $_.Trim() } | Where-Object { $_ }
    } else {
        $WindowsQuantaRepos
    }
    foreach ($r in $toClone) {
        Clone-OrUpdateRepo -RepoName $r
    }
}

if ($CloneOnly) {
    Write-Host "[ok] All requested repositories cloned into $Workspace." -ForegroundColor Green
    exit 0
}

$instDir = Join-Path $Workspace "prismquanta\installer"
$buildDir = Join-Path $instDir "build"

if (Get-Command cmake -ErrorAction SilentlyContinue) {
    $genArgs = @()
    if (Get-Command ninja -ErrorAction SilentlyContinue) {
        $genArgs = @("-G", "Ninja")
    } elseif (Get-Command mingw32-make -ErrorAction SilentlyContinue) {
        $genArgs = @("-G", "MinGW Makefiles")
    }
    cmake -S $instDir -B $buildDir @genArgs -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed." }
    cmake --build $buildDir --target prismquanta_installer
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed." }
} elseif (Get-Command mingw32-make -ErrorAction SilentlyContinue) {
    mingw32-make -C $instDir all
    if ($LASTEXITCODE -ne 0) { throw "mingw32-make build failed." }
} else {
    throw "CMake or mingw32-make plus a C++17 compiler (MinGW g++) is required."
}

$instExe = Join-Path $buildDir "prismquanta_installer.exe"
if (-not (Test-Path $instExe)) { throw "Built installer not found at $instExe" }

if (-not $DryRun) {
    New-Item -ItemType Directory -Force -Path $BinDir | Out-Null
    Copy-Item -Path $instExe -Destination (Join-Path $BinDir "prismquanta_installer.exe") -Force
    Write-Host "[ok] Installed prismquanta_installer.exe -> $BinDir" -ForegroundColor Green
}

$argsList = @("--workspace-root", $Workspace, "--quanta-home", $QuantaHome, "--bin-dir", $BinDir)
if ($NoPath) { $argsList += "--no-path" }
if ($DryRun) { $argsList += "--dry-run" }
if ($Jobs -gt 0) { $argsList += @("--jobs", "$Jobs") }
if ($InstallCore) {
    $argsList += "--install-core"
} elseif (-not [string]::IsNullOrWhiteSpace($Projects)) {
    $argsList += @("--projects", $Projects)
}

& $instExe @argsList
exit $LASTEXITCODE
