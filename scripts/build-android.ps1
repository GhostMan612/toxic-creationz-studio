param(
    [string]$InstallDevice = "",
    [switch]$IncludeX86
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot

# 1. Android SDK (the local SDK lives under C:\android\sdk).
$AndroidHome = if ($env:ANDROID_HOME) { $env:ANDROID_HOME }
                elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
                elseif (Test-Path "C:\android\sdk\platform-tools") { "C:\android\sdk" }
                else { "C:\android" }

if (-not (Test-Path (Join-Path $AndroidHome "platform-tools"))) {
    throw "Android SDK not found. Set ANDROID_HOME to a SDK containing platform-tools."
}
$env:ANDROID_HOME = $AndroidHome
$env:ANDROID_SDK_ROOT = $AndroidHome

# 2. Java 17+ (Gradle 8.13 runs on 17/21; this machine's default Java is 25).
$JdkCandidates = @()
if ($env:JAVA_HOME) { $JdkCandidates += $env:JAVA_HOME }
$GradleJdks = Join-Path $env:USERPROFILE ".gradle\jdks"
if (Test-Path $GradleJdks) {
    $JdkCandidates += Get-ChildItem $GradleJdks -Directory | Where-Object Name -like "*17*" | Select-Object -ExpandProperty FullName
}
$JavaHome = $JdkCandidates | Where-Object { $_ -and (Test-Path (Join-Path $_ "bin\java.exe")) } | Select-Object -First 1
if (-not $JavaHome) { throw "JDK 17+ not found (set JAVA_HOME or install a Gradle JDK toolchain)." }
$env:JAVA_HOME = $JavaHome
Write-Host "[ANDROID] JAVA_HOME=$JavaHome"

# 3. Gradle assembleDebug.
Push-Location (Join-Path $RepoRoot "android")
try {
    $GradleArgs = @(":app:assembleDebug", "--no-daemon")
    if ($IncludeX86) { $GradleArgs += "-PtcsIncludeX86=true" }
    # cmd merges JVM/Gradle stderr into stdout: with $ErrorActionPreference=Stop,
    # PowerShell 5.1 otherwise treats an innocuous JVM warning as a fatal error.
    & cmd /c (".\gradlew.bat " + ($GradleArgs -join " ") + " 2>&1")
    if ($LASTEXITCODE -ne 0) { throw "gradlew assembleDebug failed: $LASTEXITCODE" }
} finally {
    Pop-Location
}

$Apk = Join-Path $RepoRoot "android\app\build\outputs\apk\debug\app-debug.apk"
if (-not (Test-Path $Apk)) { throw "APK missing: $Apk" }

# 4. Verify 16 KB (0x4000) LOAD alignment of the native library inside the APK.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$Temp = Join-Path $env:TEMP ("tcs-apk-" + [guid]::NewGuid().ToString("N"))
try {
    New-Item -ItemType Directory -Path $Temp | Out-Null
    $So = Join-Path $Temp "libtcs_android_audio.so"
    $Archive = [System.IO.Compression.ZipFile]::OpenRead($Apk)
    try {
        $Entry = $Archive.Entries | Where-Object { $_.FullName -eq "lib/arm64-v8a/libtcs_android_audio.so" } | Select-Object -First 1
        if ($null -eq $Entry) { throw "libtcs_android_audio.so not found in APK" }
        [System.IO.Compression.ZipFileExtensions]::ExtractToFile($Entry, $So, $true)
    } finally {
        $Archive.Dispose()
    }

    $Ndk = Get-ChildItem (Join-Path $AndroidHome "ndk") -Directory |
        Sort-Object { [version]($_.Name.Split("-")[0]) } -Descending | Select-Object -First 1
    if ($null -eq $Ndk) { throw "No NDK under $AndroidHome\ndk" }
    $ReadElf = Get-ChildItem $Ndk.FullName -Recurse -Filter "llvm-readelf.exe" | Select-Object -First 1
    if ($null -eq $ReadElf) { throw "llvm-readelf.exe not found in $($Ndk.FullName)" }

    $LoadLines = @(& $ReadElf.FullName -l $So | Select-String "LOAD")
    if ($LoadLines.Count -eq 0) { throw "No LOAD segments reported for $So" }
    foreach ($line in $LoadLines) {
        $Align = ($line.ToString().Trim() -split "\s+")[-1]
        if ($Align -ne "0x4000") {
            throw "ELF LOAD segment is not 16 KB aligned (got $Align): $($line.ToString().Trim())"
        }
    }
    Write-Host "[ANDROID] $Apk built; $($LoadLines.Count) LOAD segment(s) all 0x4000-aligned" -ForegroundColor Green
} finally {
    if (Test-Path $Temp) { Remove-Item $Temp -Recurse -Force }
}

# 5. Optional on-device launch smoke.
if ($InstallDevice) {
    $Adb = Join-Path $AndroidHome "platform-tools\adb.exe"
    & $Adb -s $InstallDevice install -r $Apk
    if ($LASTEXITCODE -ne 0) { throw "adb install failed: $LASTEXITCODE" }

    & $Adb -s $InstallDevice shell am start -n "com.toxiccreationz.studio/.MainActivity"
    if ($LASTEXITCODE -ne 0) { throw "adb am start failed: $LASTEXITCODE" }

    Start-Sleep -Seconds 3
    $Logcat = (& $Adb -s $InstallDevice logcat -d -t 400) -join "`n"
    if ($Logcat -match "FATAL EXCEPTION|UnsatisfiedLinkError") {
        throw "Device launch crash detected in logcat"
    }
    if ($Logcat -notmatch "Oboe|AAudio|AudioStream") {
        Write-Warning "No Oboe stream-open line found in the last 400 logcat lines"
    }
    Write-Host "[ANDROID] Device launch smoke passed on $InstallDevice" -ForegroundColor Green
}
