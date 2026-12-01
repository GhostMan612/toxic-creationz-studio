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

$Gate = [System.Threading.Mutex]::new($false, "Local\ToxicCreationzStudio-SmokeGate")
$HaveGate = $false
try {
    # Serialize native smoke suites, including Release vs ASAN. The GUI app's
    # single-instance lifecycle must not turn a second launch into a false pass.
    try { $HaveGate = $Gate.WaitOne([TimeSpan]::FromMinutes(30)) }
    catch [System.Threading.AbandonedMutexException] { $HaveGate = $true }
    if (-not $HaveGate) { throw "Timed out waiting for the native smoke gate" }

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
        Write-Host "[SMOKE_RUN] $i/$Runs exit=0, final PASS verified"
    }
    Write-Host "[SMOKE_GATE] $Runs/$Runs PASS; logs: $LogDirectory"
} finally {
    if ($HaveGate) { $Gate.ReleaseMutex() }
    $Gate.Dispose()
}
