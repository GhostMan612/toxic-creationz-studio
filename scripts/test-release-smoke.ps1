param(
    [Parameter(Mandatory = $true)]
    [string]$ZipPath,
    [int]$Runs = 1,
    [string]$WorkDirectory = (Join-Path $env:TEMP ("tcs-release-smoke-" + [guid]::NewGuid().ToString("N")))
)

# test-release-smoke.ps1 — release smoke check (C-10).
# Unzips a packaged release, runs the packaged exe --smoke-test, asserts the
# final PASS line. This is the release gate, not the CI gate: it proves what
# users download, not what CI built. Runs on Windows only, against a real
# release zip — it cannot run on the Linux VM (no Windows toolchain, no exe).
# Usage:
#   .\scripts\test-release-smoke.ps1 -ZipPath dist\ToxicCreationzStudio-win64.zip
#   .\scripts\test-release-smoke.ps1 -ZipPath dist\ToxicCreationzStudio-win64.zip -Runs 5

$ErrorActionPreference = "Stop"

$ZipPath = (Resolve-Path $ZipPath).Path
New-Item -ItemType Directory -Force -Path $WorkDirectory | Out-Null
$WorkDirectory = (Resolve-Path $WorkDirectory).Path
$ExtractDir = Join-Path $WorkDirectory "extracted"

Write-Host "[RELEASE_SMOKE] Zip: $ZipPath"
Write-Host "[RELEASE_SMOKE] Work dir: $WorkDirectory"

Expand-Archive -Path $ZipPath -DestinationPath $ExtractDir -Force

# package-windows.ps1 names the exe "Toxic Creationz Studio.exe" inside the zip.
$ExePath = Join-Path $ExtractDir "Toxic Creationz Studio.exe"
if (-not (Test-Path $ExePath)) {
    throw "Packaged exe not found in release zip: $ExePath"
}

$Gate = [System.Threading.Mutex]::new($false, "Local\ToxicCreationzStudio-SmokeGate")
$HaveGate = $false
try {
    # Serialize native smoke suites, including Release vs ASAN. The GUI app's
    # single-instance lifecycle must not turn a second launch into a false pass.
    try { $HaveGate = $Gate.WaitOne([TimeSpan]::FromMinutes(30)) }
    catch [System.Threading.AbandonedMutexException] { $HaveGate = $true }
    if (-not $HaveGate) { throw "Timed out waiting for the native smoke gate" }

    for ($i = 1; $i -le $Runs; $i++) {
        $StdoutPath = Join-Path $WorkDirectory "release-smoke-$i.stdout.log"
        $StderrPath = Join-Path $WorkDirectory "release-smoke-$i.stderr.log"
        # This is a Windows GUI subsystem executable. Bare '& exe' can return before
        # it finishes and leave LASTEXITCODE unchanged. Always wait on the process.
        $Process = Start-Process -FilePath $ExePath -ArgumentList "--smoke-test" `
            -WorkingDirectory $ExtractDir -NoNewWindow -Wait -PassThru `
            -RedirectStandardOutput $StdoutPath -RedirectStandardError $StderrPath
        $Stdout = [System.IO.File]::ReadAllText($StdoutPath)
        $Stderr = [System.IO.File]::ReadAllText($StderrPath)
        Write-Host $Stdout
        if ($Stderr.Length -gt 0) { Write-Host $Stderr }
        if ($null -eq $Process.ExitCode -or $Process.ExitCode -ne 0) {
            throw "Release smoke test run $i failed (exit $($Process.ExitCode)); logs: $WorkDirectory"
        }
        if ($Stdout -notmatch '\[SMOKE_TEST\] PASS:' -or
            ($Stdout + $Stderr) -match '\[SMOKE_TEST\] FAIL:|ERROR: AddressSanitizer') {
            throw "Release smoke test run $i did not report a clean final PASS; logs: $WorkDirectory"
        }
        Write-Host "[RELEASE_SMOKE_RUN] $i/$Runs exit=0, final PASS verified"
    }
    Write-Host "[RELEASE_SMOKE] $Runs/$Runs PASS; zip: $ZipPath; logs: $WorkDirectory"
} finally {
    if ($HaveGate) { $Gate.ReleaseMutex() }
    $Gate.Dispose()
}
