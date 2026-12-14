<#
.SYNOPSIS
  PrismQuanta Monitored Development Controller (Native Windows PowerShell).

.DESCRIPTION
  Connects quanta_tissu (TissDB), quanta_retina (dashboard), quanta_lista (tasks),
  quanta_glia (commands/governance), quanta_alarma (audit), and quanta_pulsa (telemetry)
  around a local project, persisting knowledge base and improvement snapshots in TissDB.

.EXAMPLE
  .\scripts\monitored_dev.ps1 init -AutoBuild
  .\scripts\monitored_dev.ps1 snapshot -Note "Cleaned interface rules" -Lesson "Check closing XML tags"
  .\scripts\monitored_dev.ps1 task add -Description "Add SDD cards" -Priority high
  .\scripts\monitored_dev.ps1 kb history
  .\scripts\monitored_dev.ps1 stop
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet("init", "start", "stop", "status", "snapshot", "record", "task", "kb", "glia", "watch", "help")]
    [string]$Command = "help",

    [Parameter(Position = 1)]
    [string]$SubAction = "",

    [string]$Project = "",
    [string]$Workspace = "",
    [string]$QuantaHome = (Join-Path $env:USERPROFILE ".quanta"),
    [string]$GliaHome = (Join-Path $env:USERPROFILE ".glia"),
    [int]$TissDbPort = 9876,
    [int]$RetinaPort = 4173,
    [string]$TissDbName = "knowledge_base",
    [string]$TissDbToken = "static_test_token",
    [switch]$AutoBuild,
    [string]$Note = "",
    [string]$Lesson = "",
    [string]$Description = "",
    [string]$Priority = "medium",
    [string]$TaskId = "",
    [string]$Summary = "",
    [string]$Title = "",
    [string]$Kind = "improvement",
    [int]$Interval = 30
)

$ErrorActionPreference = "Stop"

$PrismRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Project)) { $Project = $PrismRoot }
$Project = (Resolve-Path $Project).Path
if ([string]::IsNullOrWhiteSpace($Workspace)) { $Workspace = Split-Path -Parent $PrismRoot }
$Workspace = (Resolve-Path $Workspace).Path

$ProjectName = Split-Path -Leaf $Project
$BinDir = Join-Path $QuantaHome "bin"
$DevHome = Join-Path $QuantaHome ("monitored\" + $ProjectName)
$TissDbUrl = "http://127.0.0.1:$TissDbPort"
$RetinaUrl = "http://localhost:$RetinaPort"
$RetinaLoopbackUrl = "http://127.0.0.1:$RetinaPort"
$Engine = Join-Path $PSScriptRoot "monitored_dev_engine.py"
$RetinaBridge = Join-Path $PSScriptRoot "retina_tissdb_bridge.py"

$env:PATH = "$BinDir;$env:PATH"
$env:GLIA_HOME = $GliaHome

function Ensure-Dirs {
    foreach ($sub in @("tissdb_data", "queue\pending", "queue\in_progress", "queue\completed", "queue\failed", "pulsa", "reports", "retina", "logs", "run")) {
        New-Item -ItemType Directory -Force -Path (Join-Path $DevHome $sub) | Out-Null
    }
}

function Test-HttpAlive {
    param([string]$Url)
    try {
        $resp = Invoke-WebRequest -Uri $Url -UseBasicParsing -TimeoutSec 2 -ErrorAction Stop
        return ($resp.StatusCode -ge 200 -and $resp.StatusCode -lt 500)
    } catch {
        return $false
    }
}

function Get-PythonExe {
    foreach ($cand in @("python", "python3")) {
        $c = Get-Command $cand -ErrorAction SilentlyContinue
        if ($c) { return $c.Source }
    }
    throw "Python 3 is required to run monitored_dev_engine.py."
}

function Invoke-Engine {
    param([string]$SubCmd, [string[]]$ExtraArgs = @())
    $py = Get-PythonExe
    $baseArgs = @(
        $Engine, $SubCmd,
        "--project-dir", $Project,
        "--project-name", $ProjectName,
        "--dev-home", $DevHome,
        "--workspace-root", $Workspace,
        "--quanta-home", $QuantaHome,
        "--bin-dir", $BinDir,
        "--glia-home", $GliaHome,
        "--tissdb-url", $TissDbUrl,
        "--tissdb-db", $TissDbName,
        "--tissdb-token", $TissDbToken,
        "--retina-url", $RetinaUrl
    ) + $ExtraArgs
    & $py @baseArgs
}

function Start-TissDb {
    if (Test-HttpAlive "$TissDbUrl/_health") {
        Write-Host "[ok] TissDB already running at $TissDbUrl" -ForegroundColor Green
        return
    }
    $tissExe = Get-Command "tissdb.exe" -ErrorAction SilentlyContinue
    if (-not $tissExe) {
        Write-Host "[warn] tissdb.exe not found in $BinDir or PATH; snapshots will be saved locally until tissdb is built." -ForegroundColor Yellow
        return
    }
    Write-Host "[info] Starting TissDB at $TissDbUrl..." -ForegroundColor Cyan
    $proc = Start-Process -FilePath $tissExe.Source `
        -ArgumentList @("--port", "$TissDbPort", "--bind", "127.0.0.1", "--data-dir", (Join-Path $DevHome "tissdb_data")) `
        -RedirectStandardOutput (Join-Path $DevHome "logs\tissdb.log") `
        -RedirectStandardError (Join-Path $DevHome "logs\tissdb.err.log") `
        -WindowStyle Hidden -PassThru
    Set-Content -Path (Join-Path $DevHome "run\tissdb.pid") -Value "$($proc.Id)"
    for ($i = 0; $i -lt 25; $i++) {
        if (Test-HttpAlive "$TissDbUrl/_health") {
            Write-Host "[ok] TissDB ready at $TissDbUrl" -ForegroundColor Green
            return
        }
        Start-Sleep -Milliseconds 200
    }
    Write-Host "[warn] TissDB did not respond to /_health yet; inspect $DevHome\logs\tissdb.log" -ForegroundColor Yellow
}

function Start-Retina {
    if (Test-HttpAlive "$RetinaLoopbackUrl/_health") {
        Write-Host "[ok] Retina scratchpad already running at $RetinaUrl and $RetinaLoopbackUrl" -ForegroundColor Green
        return
    }
    $frontendDir = Join-Path $Workspace "quanta_retina\app\frontend"
    $catalogYml = Join-Path $Workspace "quanta_retina\app\backend\db\catalog.yml"
    if (-not (Test-Path (Join-Path $frontendDir "public\index.html"))) {
        Write-Host "[warn] quanta_retina frontend not found under $frontendDir; Retina JSON snapshot will still be exported." -ForegroundColor Yellow
        return
    }
    $py = Get-PythonExe
    Write-Host "[info] Starting dual-stack Retina-to-TissDB scratchpad at $RetinaUrl and $RetinaLoopbackUrl..." -ForegroundColor Cyan
    $bridgeArgs = @(
        $RetinaBridge,
        "--port", "$RetinaPort",
        "--frontend-dir", $frontendDir,
        "--dev-home", $DevHome,
        "--project-name", $ProjectName,
        "--tissdb-url", $TissDbUrl,
        "--tissdb-db", $TissDbName,
        "--tissdb-token", $TissDbToken
    )
    if (Test-Path $catalogYml) {
        $bridgeArgs += @("--catalog-yml", $catalogYml)
    }
    $proc = Start-Process -FilePath $py `
        -ArgumentList $bridgeArgs `
        -RedirectStandardOutput (Join-Path $DevHome "logs\retina.log") `
        -RedirectStandardError (Join-Path $DevHome "logs\retina.err.log") `
        -WindowStyle Hidden -PassThru
    Set-Content -Path (Join-Path $DevHome "run\retina.pid") -Value "$($proc.Id)"
    for ($i = 0; $i -lt 25; $i++) {
        if (Test-HttpAlive "$RetinaLoopbackUrl/_health") {
            Write-Host "[ok] Retina scratchpad ready at $RetinaUrl and $RetinaLoopbackUrl (auto-authenticated, synced to TissDB)" -ForegroundColor Green
            return
        }
        Start-Sleep -Milliseconds 200
    }
    Write-Host "[warn] Retina scratchpad did not respond to /_health yet; inspect $DevHome\logs\retina.err.log" -ForegroundColor Yellow
}

function Stop-TrackedService {
    param([string]$Name)
    $pidFile = Join-Path $DevHome ("run\" + $Name + ".pid")
    if (Test-Path $pidFile) {
        $procId = [int](Get-Content $pidFile -Raw).Trim()
        Stop-Process -Id $procId -Force -ErrorAction SilentlyContinue
        Remove-Item $pidFile -Force -ErrorAction SilentlyContinue
        Write-Host "[ok] Stopped $Name (PID $procId)" -ForegroundColor Green
    } else {
        Write-Host "[info] $Name not tracked by PID file."
    }
}

function Maybe-BuildTools {
    $pairs = @(
        @("tissdb.exe", "quanta_tissu"),
        @("glia.exe", "quanta_glia"),
        @("quanta_alarma_audit.exe", "quanta_alarma"),
        @("QuantaPulsa.exe", "quanta_pulsa"),
        @("QuantaGraph.exe", "quanta_retina")
    )
    $missing = @()
    foreach ($p in $pairs) {
        if (-not (Get-Command $p[0] -ErrorAction SilentlyContinue)) {
            $missing += $p[1]
        }
    }
    if ($missing.Count -eq 0) {
        Write-Host "[ok] All native Windows monitored-development binaries are present." -ForegroundColor Green
        return
    }
    $csv = $missing -join ","
    if ($AutoBuild) {
        $inst = Join-Path $BinDir "prismquanta_installer.exe"
        if (-not (Test-Path $inst)) { $inst = Join-Path $PrismRoot "installer\build\prismquanta_installer.exe" }
        if (Test-Path $inst) {
            Write-Host "[info] Building missing projects via prismquanta_installer.exe: $csv" -ForegroundColor Cyan
            & $inst --workspace-root $Workspace --quanta-home $QuantaHome --bin-dir $BinDir --projects $csv
        } else {
            Write-Host "[warn] prismquanta_installer.exe not found; build it first or run .\install.ps1" -ForegroundColor Yellow
        }
    } else {
        Write-Host "[info] Missing binaries from: $csv (pass -AutoBuild to compile them automatically)." -ForegroundColor Yellow
    }
}

switch ($Command) {
    "help" {
        Get-Help $MyInvocation.MyCommand.Path -Detailed
    }
    "init" {
        Ensure-Dirs
        Maybe-BuildTools
        Start-TissDb
        Start-Retina
        Invoke-Engine "init-kb"
        Invoke-Engine "snapshot" @("--note", "Initial monitored development baseline")
        Write-Host "`nMonitored development ready for '$ProjectName'." -ForegroundColor Green
        Write-Host "  Retina UI:       $RetinaUrl  (also $RetinaLoopbackUrl)"
        Write-Host "  Retina Snapshot: $RetinaUrl/examples/${ProjectName}_monitored.json"
        Write-Host "  TissDB KB:       $TissDbUrl/$TissDbName"
    }
    "start" {
        Ensure-Dirs
        Start-TissDb
        Start-Retina
    }
    "stop" {
        Stop-TrackedService "retina"
        Stop-TrackedService "tissdb"
    }
    "status" {
        Write-Host "=== PrismQuanta Monitored Dev Status ($ProjectName) ==="
        Write-Host "Project:  $Project"
        Write-Host "Dev Home: $DevHome"
        Write-Host ("TissDB:   " + ($(if (Test-HttpAlive "$TissDbUrl/_health") { "RUNNING ($TissDbUrl)" } else { "STOPPED ($TissDbUrl)" })))
        Write-Host ("Retina:   " + ($(if (Test-HttpAlive "$RetinaLoopbackUrl/_health") { "RUNNING ($RetinaUrl | $RetinaLoopbackUrl)" } else { "STOPPED ($RetinaUrl)" })))
        foreach ($t in @("tissdb.exe", "glia.exe", "quanta_alarma_audit.exe", "QuantaPulsa.exe", "QuantaGraph.exe")) {
            $c = Get-Command $t -ErrorAction SilentlyContinue
            Write-Host ("Tool {0}: {1}" -f $t, $(if ($c) { $c.Source } else { "missing" }))
        }
    }
    { $_ -in @("snapshot", "record") } {
        Ensure-Dirs
        $extra = @()
        if ($Note) { $extra += @("--note", $Note) }
        if ($Lesson) { $extra += @("--lesson", $Lesson) }
        Invoke-Engine "snapshot" $extra
    }
    "task" {
        Ensure-Dirs
        if ($SubAction -eq "add") {
            Invoke-Engine "task" @("add", "--description", $Description, "--priority", $Priority)
        } elseif ($SubAction -eq "list") {
            Invoke-Engine "task" @("list")
        } elseif ($SubAction -eq "complete") {
            Invoke-Engine "task" @("complete", "--task-id", $TaskId, "--summary", $Summary)
            Invoke-Engine "snapshot" @("--note", "Completed ${TaskId}: ${Summary}")
        } else {
            throw "Specify SubAction: add, list, or complete"
        }
    }
    "kb" {
        Ensure-Dirs
        if ($SubAction -eq "add") {
            Invoke-Engine "kb" @("add", "--kind", $Kind, "--title", $Title, "--summary", $Summary, "--lesson", $Lesson)
        } else {
            Invoke-Engine "kb" @("history")
        }
    }
    "glia" {
        Push-Location $Project
        try { & glia.exe $SubAction } finally { Pop-Location }
    }
    "watch" {
        Ensure-Dirs
        Write-Host "[info] Watching $Project every ${Interval}s (Ctrl+C to stop)..." -ForegroundColor Cyan
        $lastSig = ""
        while ($true) {
            $sha = (git -C $Project rev-parse HEAD 2>$null)
            $dirty = (git -C $Project status --porcelain 2>$null | Measure-Object).Count
            $sig = "${sha}:${dirty}"
            if ($sig -ne $lastSig) {
                Invoke-Engine "snapshot" @("--note", "Auto watch snapshot ($sig)")
                $lastSig = $sig
            }
            Start-Sleep -Seconds $Interval
        }
    }
}
