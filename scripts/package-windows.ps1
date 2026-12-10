param(
    [string]$BuildConfig = "Release",
    [string]$OutputDir = "dist"
)

$ErrorActionPreference = "Stop"

$ExePath = Join-Path "build\AIDAW_artefacts" "$BuildConfig\AI DAW.exe"
if (-not (Test-Path $ExePath)) {
    throw "Compiled executable not found at $ExePath"
}

# A zero-filled / partially linked exe passes Test-Path but silently poisons
# the portable release. Verify the PE MZ signature before packaging.
$Stream = [System.IO.File]::OpenRead((Resolve-Path $ExePath).Path)
try {
    $Header = New-Object byte[] 2
    if ($Stream.Read($Header, 0, 2) -ne 2 -or $Header[0] -ne 0x4D -or $Header[1] -ne 0x5A) {
        throw "Compiled executable is not a valid PE image: $ExePath"
    }
} finally {
    $Stream.Dispose()
}

$StageDir = Join-Path $OutputDir "ToxicCreationzStudio-win64"
$ZipPath  = Join-Path $OutputDir "ToxicCreationzStudio-win64.zip"

if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
if (Test-Path $ZipPath)  { Remove-Item -Force $ZipPath }

New-Item -ItemType Directory -Force -Path $StageDir | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $StageDir "mcp") | Out-Null

Copy-Item $ExePath (Join-Path $StageDir "Toxic Creationz Studio.exe")
Copy-Item "mcp\daw_mcp_server.py"  (Join-Path $StageDir "mcp\daw_mcp_server.py")
Copy-Item "mcp\ai_audio_worker.py" (Join-Path $StageDir "mcp\ai_audio_worker.py")
Copy-Item "mcp\llm_router.py"     (Join-Path $StageDir "mcp\llm_router.py")
Copy-Item "mcp\requirements.txt"   (Join-Path $StageDir "mcp\requirements.txt")
Copy-Item "mcp\audio_identify_worker.py" (Join-Path $StageDir "mcp\audio_identify_worker.py")
Copy-Item "mcp\voice_clone_worker.py"    (Join-Path $StageDir "mcp\voice_clone_worker.py")
Copy-Item "mcp\riff_remixer.py"          (Join-Path $StageDir "mcp\riff_remixer.py")
Copy-Item "mcp\vo_academy_worker.py"     (Join-Path $StageDir "mcp\vo_academy_worker.py")
Copy-Item "mcp\lan_companion_server.py" (Join-Path $StageDir "mcp\lan_companion_server.py")
Copy-Item "mcp\companion_ui.html"       (Join-Path $StageDir "mcp\companion_ui.html")
# The three docs are required package contents, exactly like the mcp/ files
# above: a missing doc fails the package loudly (audit D9) instead of being
# silently omitted.
foreach ($doc in @("README.md", "docs\GHOST_KNOWLEDGE.md", "docs\PLUGIN_LINKS.md")) {
    if (-not (Test-Path $doc)) {
        throw "Required doc missing, refusing to package: $doc"
    }
}
Copy-Item "README.md" (Join-Path $StageDir "README.md")
Copy-Item "docs\GHOST_KNOWLEDGE.md" (Join-Path $StageDir "GHOST_KNOWLEDGE.md")
Copy-Item "docs\PLUGIN_LINKS.md" (Join-Path $StageDir "PLUGIN_LINKS.md")

# VERSION.txt (W-02): the tag is the source of truth for the version; the
# EXE's file version follows the CMake version, derived from the same tag.
# LICENSE is not staged in the ZIP: the repo license is the
# personal-use LICENSE at the root (Glenn's decision, 8 Dec 2026),
# and the 15-file package gate is unchanged.
$VersionTag = (git describe --tags --match "v*" --abbrev=0 2>$null)
if ($LASTEXITCODE -ne 0 -or -not $VersionTag) { $VersionTag = "dev" }
$CommitSha = (git rev-parse HEAD 2>$null)
if ($LASTEXITCODE -ne 0 -or -not $CommitSha) { $CommitSha = "unknown" }
@(
    "Toxic Creationz Studio"
    "version: $VersionTag"
    "commit: $CommitSha"
) | Set-Content -Path (Join-Path $StageDir "VERSION.txt") -Encoding utf8

# Build the archive with an explicit forward-slash entry name. Windows
# PowerShell 5.1's Compress-Archive writes `mcp\daw_mcp_server.py` (a
# backslash), which is not the ZIP-spec path form and breaks the GetEntry
# validation below as well as non-Windows extractors. PowerShell 7 happened
# to write forward slashes, so the gate was version-dependent.
if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$ZipStream = [System.IO.File]::Open($ZipPath, [System.IO.FileMode]::CreateNew)
try {
    $ZipWriter = New-Object System.IO.Compression.ZipArchive($ZipStream, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        $StageRoot = (Resolve-Path $StageDir).Path
        Get-ChildItem -Path $StageRoot -Recurse -File | ForEach-Object {
            $RelativeName = $_.FullName.Substring($StageRoot.Length + 1).Replace('\', '/')
            $Entry = $ZipWriter.CreateEntry($RelativeName, [System.IO.Compression.CompressionLevel]::Optimal)
            $EntryStream = $Entry.Open()
            try {
                $SourceStream = [System.IO.File]::OpenRead($_.FullName)
                try { $SourceStream.CopyTo($EntryStream) } finally { $SourceStream.Dispose() }
            } finally { $EntryStream.Dispose() }
        }
    } finally { $ZipWriter.Dispose() }
} finally { $ZipStream.Dispose() }

# Validate the zip against the same gate the brief records for the manual
# check (audit D9): exactly the 15 expected files, no more and no fewer, and
# every packaged file's SHA-256 must match its source. Entry names in the zip
# use forward slashes; directory entries (empty Name) are not files.
$ExpectedFiles = [ordered]@{
    "Toxic Creationz Studio.exe"   = $ExePath
    "mcp/daw_mcp_server.py"        = "mcp\daw_mcp_server.py"
    "mcp/ai_audio_worker.py"       = "mcp\ai_audio_worker.py"
    "mcp/llm_router.py"            = "mcp\llm_router.py"
    "mcp/requirements.txt"         = "mcp\requirements.txt"
    "mcp/audio_identify_worker.py" = "mcp\audio_identify_worker.py"
    "mcp/voice_clone_worker.py"    = "mcp\voice_clone_worker.py"
    "mcp/riff_remixer.py"          = "mcp\riff_remixer.py"
    "mcp/vo_academy_worker.py"     = "mcp\vo_academy_worker.py"
    "mcp/lan_companion_server.py"   = "mcp\lan_companion_server.py"
    "mcp/companion_ui.html"         = "mcp\companion_ui.html"
    "README.md"                    = "README.md"
    "GHOST_KNOWLEDGE.md"           = "docs\GHOST_KNOWLEDGE.md"
    "PLUGIN_LINKS.md"              = "docs\PLUGIN_LINKS.md"
    "VERSION.txt"                  = (Join-Path $StageDir "VERSION.txt")
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$Archive = [System.IO.Compression.ZipFile]::OpenRead((Resolve-Path $ZipPath).Path)
try {
    $FileEntries = @($Archive.Entries | Where-Object { $_.Name -ne "" })
    if ($FileEntries.Count -ne $ExpectedFiles.Count) {
        throw "Release zip has $($FileEntries.Count) files, expected $($ExpectedFiles.Count): $ZipPath"
    }
    $Sha256 = [System.Security.Cryptography.SHA256]::Create()
    try {
        foreach ($zipName in $ExpectedFiles.Keys) {
            $entry = $Archive.GetEntry($zipName)
            if ($null -eq $entry) { throw "Release zip is missing expected file: $zipName" }
            $entryStream = $entry.Open()
            try {
                $zipHash = ([System.BitConverter]::ToString($Sha256.ComputeHash($entryStream))).Replace("-", "").ToLowerInvariant()
            } finally {
                $entryStream.Dispose()
            }
            $sourceHash = (Get-FileHash -Algorithm SHA256 -Path $ExpectedFiles[$zipName]).Hash.ToLowerInvariant()
            if ($zipHash -ne $sourceHash) {
                throw "Release zip file hash mismatch for ${zipName}: packaged $zipHash != source $sourceHash"
            }
        }
        foreach ($entry in $FileEntries) {
            if (-not $ExpectedFiles.Contains($entry.FullName)) {
                throw "Release zip contains unexpected file: $($entry.FullName)"
            }
        }
    } finally {
        $Sha256.Dispose()
    }
} finally {
    $Archive.Dispose()
}

Write-Host "[PACKAGE] Validated $ZipPath (15 files, all SHA-256 hashes match sources)" -ForegroundColor Green

# SHA256SUMS.txt (W-04): one line per release artifact, `sha256sum` format,
# written alongside the ZIP (not inside it) so a user can verify a download
# with `sha256sum -c SHA256SUMS.txt`. Covers the ZIP and the SBOM when it
# is present; the release workflow publishes it with the release (W-03's
# draft already includes publishing it).
$ChecksumLines = @()
$ZipHash = (Get-FileHash -Algorithm SHA256 -Path $ZipPath).Hash.ToLowerInvariant()
$ChecksumLines += "$ZipHash  ToxicCreationzStudio-win64.zip"
$SbomPath = "sbom.cdx.json"
if (Test-Path $SbomPath) {
    $SbomHash = (Get-FileHash -Algorithm SHA256 -Path $SbomPath).Hash.ToLowerInvariant()
    $ChecksumLines += "$SbomHash  sbom.cdx.json"
}
$ChecksumPath = Join-Path $OutputDir "SHA256SUMS.txt"
$ChecksumLines | Set-Content -Path $ChecksumPath -Encoding ascii

Write-Host "[PACKAGE] Created $ZipPath ($((Get-Item $ZipPath).Length) bytes)" -ForegroundColor Green
Write-Host "[PACKAGE] Wrote $ChecksumPath ($($ChecksumLines.Count) checksums)" -ForegroundColor Green
