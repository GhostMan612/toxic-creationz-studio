param(
    [string]$BuildDir = "build",
    [string]$BuildConfig = "Release",
    [ValidateRange(1, 100)][int]$Runs = 5,
    [string]$LogDirectory = (Join-Path $env:TEMP ("tcs-smoke-" + [guid]::NewGuid().ToString("N")))
)

$ErrorActionPreference = "Stop"
$ExePath = Join-Path $BuildDir "AIDAW_artefacts\$BuildConfig\AI DAW.exe"
$ExePath = (Resolve-Path $ExePath).Path
New-Item -ItemType Directory -Force -Path $LogDirectory | Out-Null
$LogDirectory = (Resolve-Path $LogDirectory).Path

# D15 (Glenn, 6 Dec 2026 — DECIDED): ONE JSON file per run at
# docs/qa/runs/<date>_<sha>.json, with the v1.2 QA-M15 fields verbatim
# (schema_version added; runner substituted for device_model/android_api).
# CI-only: a local run must NOT modify the record (T5-01 acceptance (2)),
# so this is a no-op outside GitHub Actions. A failing run writes a
# "fail" record and still fails the job — the record write runs in a
# finally block, so it cannot swallow the failure.
function Write-D15SmokeRecord {
    param(
        [ValidateSet("pass", "fail", "flaky", "quarantined")][string]$Status,
        [int]$Runs,
        [int]$RunsPassed
    )

    if ($env:GITHUB_ACTIONS -ne "true") { return $null }

    $Sha = $env:GITHUB_SHA
    if ([string]::IsNullOrEmpty($Sha) -or $Sha -notmatch '^[0-9a-f]{40}$') {
        throw "D15 record: GITHUB_SHA is missing or not a 40-char SHA: '$Sha'"
    }

    $Date = [DateTime]::UtcNow.ToString("yyyy-MM-dd")
    $RecordDir = Join-Path (Get-Location).Path "docs\qa\runs"
    New-Item -ItemType Directory -Force -Path $RecordDir | Out-Null
    $RecordPath = Join-Path $RecordDir ("{0}_{1}.json" -f $Date, $Sha)

    $Record = [ordered]@{
        schema_version = 1
        timestamp_utc  = [DateTime]::UtcNow.ToString("o")
        suite_name     = "windows-smoke"
        git_sha        = $Sha
        status         = $Status
        runs           = $Runs
        runs_passed    = $RunsPassed
        # Must match windows-build.yml runs-on (windows-2022 at time of writing).
        runner         = "windows-2022"
        cold_start_ms  = $null
        peak_rss_mb    = $null
        log_artifact   = "windows-smoke-logs"
    }
    $Record | ConvertTo-Json -Depth 3 | Set-Content -Path $RecordPath -Encoding utf8NoBOM
    Write-Host "[SMOKE_RECORD] Wrote $RecordPath (status=$Status)"
    return $RecordPath
}

$Gate = [System.Threading.Mutex]::new($false, "Local\ToxicCreationzStudio-SmokeGate")
$HaveGate = $false
try {
    # Serialize native smoke suites, including Release vs ASAN. The GUI app's
    # single-instance lifecycle must not turn a second launch into a false pass.
    try { $HaveGate = $Gate.WaitOne([TimeSpan]::FromMinutes(30)) }
    catch [System.Threading.AbandonedMutexException] { $HaveGate = $true }
    if (-not $HaveGate) { throw "Timed out waiting for the native smoke gate" }

    $RunsPassed = 0
    try {
        for ($i = 1; $i -le $Runs; $i++) {
            $StdoutPath = Join-Path $LogDirectory "smoke-$i.stdout.log"
            $StderrPath = Join-Path $LogDirectory "smoke-$i.stderr.log"
            # This is a Windows GUI subsystem executable. Bare '& exe' can return before
            # it finishes and leave LASTEXITCODE unchanged. Always wait on the process.
            $Process = Start-Process -FilePath $ExePath -ArgumentList "--smoke-test" `
                -WorkingDirectory (Get-Location).Path -NoNewWindow -Wait -PassThru `
                -RedirectStandardOutput $StdoutPath -RedirectStandardError $StderrPath
            $Stdout = [System.IO.File]::ReadAllText($StdoutPath)
            $Stderr = [System.IO.File]::ReadAllText($StderrPath)
            Write-Host $Stdout
            if ($Stderr.Length -gt 0) { Write-Host $Stderr }
            if ($null -eq $Process.ExitCode -or $Process.ExitCode -ne 0) {
                throw "Smoke test run $i failed (exit $($Process.ExitCode)); logs: $LogDirectory"
            }
            if ($Stdout -notmatch '\[SMOKE_TEST\] PASS:' -or
                ($Stdout + $Stderr) -match '\[SMOKE_TEST\] FAIL:|ERROR: AddressSanitizer') {
                throw "Smoke test run $i did not report a clean final PASS; logs: $LogDirectory"
            }
            $RunsPassed++
            Write-Host "[SMOKE_RUN] $i/$Runs exit=0, final PASS verified"
        }
        Write-Host "[SMOKE_GATE] $Runs/$Runs PASS; logs: $LogDirectory"
    }
    finally {
        # D15: record the run (pass or fail) before the error propagates.
        # The workflow commit-back step (W2-7, DRAFT-FOR-GLENN) commits this
        # file to the PR branch; without it the record dies with the runner.
        $Status = if ($RunsPassed -eq $Runs) { "pass" } else { "fail" }
        Write-D15SmokeRecord -Status $Status -Runs $Runs -RunsPassed $RunsPassed | Out-Null
    }
} finally {
    if ($HaveGate) { $Gate.ReleaseMutex() }
    $Gate.Dispose()
}
