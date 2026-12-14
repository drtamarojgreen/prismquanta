# Proves the SDD harness can fail on broken specs, crashes, hangs, and unused facts.
# Usage: run_selftest.ps1 <sdd runner>
param(
    [Parameter(Mandatory = $true)]
    [string]$Runner
)

$ErrorActionPreference = "Continue"
$runnerPath = (Resolve-Path $Runner).Path
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("pq_sdd_selftest_" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
$origDir = Get-Location
$failures = 0

function Write-Scenario {
    param([string]$File, [string]$Card, [string[]]$ExtraLines)
    $lines = @("Scenario: under verification", "Spec: self-check", "Card: $Card") + $ExtraLines
    Set-Content -Path $File -Value ($lines -join "`n") -NoNewline
    Add-Content -Path $File -Value ""
}

function Test-Check {
    param([string]$What, [int]$ExpectedExit, [string]$ExpectedText, [string[]]$FactArgs)
    $out = & $runnerPath @FactArgs 2>&1 | Out-String
    $code = $LASTEXITCODE
    if ($code -ne $ExpectedExit -or -not $out.Contains($ExpectedText)) {
        Write-Host "not ok - ${What}: exit $code, expected $ExpectedExit and [$ExpectedText], got:"
        $out -split "`n" | ForEach-Object { Write-Host "    $_" }
        $script:failures++
    } else {
        Write-Host "ok - $What"
    }
}

try {
    Set-Location $work

    Write-Scenario "right.facts" "selftest_reports" @("Is Input = x", "Expect Value = x")
    Test-Check "a true expectation passes" 0 "1 passed, 0 failed" @("right.facts")

    Write-Scenario "wrong.facts" "selftest_reports" @("Is Input = x", "Expect Value = y")
    Test-Check "a false expectation fails" 1 "expected [y], got [x]" @("wrong.facts")

    Write-Scenario "abort.facts" "selftest_crash" @("Expect Value = reached")
    Test-Check "an abort fails even after passing checks" 1 "CRASHED" @("abort.facts")

    Write-Scenario "segv.facts" "selftest_segfault" @("Expect Value = reached")
    Test-Check "a segfault fails, and the run continues" 1 "CRASHED" @("segv.facts", "right.facts")
    Test-Check "the run continues past a crash" 1 "1 passed, 1 failed" @("segv.facts", "right.facts")

    Write-Scenario "hang.facts" "selftest_hang" @("Timeout: 1", "Expect Value = reached")
    Test-Check "a hang fails" 1 "HUNG" @("hang.facts")

    Write-Scenario "throw.facts" "selftest_throw" @("Expect Value = reached")
    Test-Check "an exception fails" 1 "threw an exception: deliberate" @("throw.facts")

    Write-Scenario "exit.facts" "selftest_exit" @("Expect Value = reached")
    Test-Check "exiting early fails, even with status 0" 1 "stopped early" @("exit.facts")

    Write-Scenario "unused.facts" "selftest_reports" @("Is Input = x", "Is Ignored = z", "Expect Value = x")
    Test-Check "a fact the card never reads fails" 1 "fact never used: Ignored" @("unused.facts")

    Write-Scenario "unevaluated.facts" "selftest_reports" @("Is Input = x", "Expect Value = x", "Expect Other = y")
    Test-Check "an expectation never evaluated fails" 1 "expectation never evaluated: Other" @("unevaluated.facts")

    Write-Scenario "nothing.facts" "selftest_nothing" @("Expect Value = x")
    Test-Check "a card that does nothing fails" 1 "expectation never evaluated: Value" @("nothing.facts")

    Write-Scenario "missing_fact.facts" "selftest_reports" @("Expect Value =")
    Test-Check "asking for an absent fact fails" 1 "does not give: Input" @("missing_fact.facts")

    Write-Scenario "stray.facts" "selftest_stray_file" @("Is Marker = a", "Expect Value = yes", "Expect Isolated = a")
    Write-Scenario "stray2.facts" "selftest_stray_file" @("Is Marker = b", "Expect Value = yes", "Expect Isolated = b")
    Test-Check "scenarios do not share a directory" 0 "2 passed, 0 failed" @("stray.facts", "stray2.facts")
    if (-not (Test-Path "left_behind.txt")) {
        Write-Host "ok - nothing is left where the suite was run"
    } else {
        Write-Host "not ok - files left behind"
        $failures++
    }

    Test-Check "a missing facts file cannot pass" 2 "could not open" @("no_such.facts")
    Set-Content -Path "empty.facts" -Value "" -NoNewline
    Test-Check "an empty facts file cannot pass" 2 "no scenarios" @("empty.facts")
    Set-Content -Path "typo.facts" -Value "Scenario: x`nSpec: s`nCard: selftest_reports`nIs Input = x`nExpct Value = x`n" -NoNewline
    Test-Check "a misspelt line cannot be ignored" 2 "not understood" @("typo.facts")
    Set-Content -Path "card.facts" -Value "Scenario: x`nSpec: s`nCard: no_such_card`nExpect Value = x`n" -NoNewline
    Test-Check "an unknown card cannot pass" 2 "no card named" @("card.facts")
    Set-Content -Path "none.facts" -Value "Scenario: x`nSpec: s`nCard: selftest_reports`nIs Input = x`n" -NoNewline
    Test-Check "a scenario that expects nothing cannot pass" 2 "expects nothing" @("none.facts")
    Set-Content -Path "nospec.facts" -Value "Scenario: x`nCard: selftest_reports`nIs Input = x`nExpect Value = x`n" -NoNewline
    Test-Check "a scenario with no source cannot pass" 2 "cites no spec" @("nospec.facts")
    Set-Content -Path "repeat.facts" -Value "Scenario: x`nSpec: s`nCard: selftest_reports`nIs Input = x`nExpect Value = x`nExpect Value = y`n" -NoNewline
    Test-Check "a repeated key cannot hide one" 2 "repeated key" @("repeat.facts")
    Test-Check "no arguments cannot pass" 2 "Usage" @()
} finally {
    Set-Location $origDir
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}

if ($failures -ne 0) {
    Write-Error "The SDD harness is not trustworthy: $failures self-test check(s) failed."
    exit 1
}
Write-Host "The SDD harness can fail: all self-test checks behaved."
exit 0
