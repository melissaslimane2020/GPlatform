[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $DistributionDirectory,

    [Parameter(Mandatory = $true)]
    [string] $RequiredResourceManifest
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

function Fail([string] $Message) {
    throw "GPlatform distribution validation FAILED: $Message"
}

function Read-Magic([string] $Path, [int] $Count) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        $bytes = New-Object byte[] $Count
        $read = $stream.Read($bytes, 0, $Count)
        if ($read -ne $Count) { Fail "File is truncated: $Path" }
        return ,$bytes
    }
    finally { $stream.Dispose() }
}

function Assert-PE([string] $Path) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        if ($stream.Length -lt 512) { Fail "Executable is implausibly small: $Path" }
        $reader = New-Object IO.BinaryReader($stream)
        if ($reader.ReadUInt16() -ne 0x5A4D) { Fail "Invalid DOS signature: $Path" }
        $stream.Position = 0x3C
        $peOffset = $reader.ReadInt32()
        if ($peOffset -lt 64 -or $peOffset -gt ($stream.Length - 4)) { Fail "Invalid PE header offset: $Path" }
        $stream.Position = $peOffset
        if ($reader.ReadUInt32() -ne 0x00004550) { Fail "Invalid PE signature: $Path" }
    }
    finally { $stream.Dispose() }
}

function Assert-MSI([string] $Path) {
    $bytes = Read-Magic $Path 8
    $expected = @(0xD0,0xCF,0x11,0xE0,0xA1,0xB1,0x1A,0xE1)
    for ($i = 0; $i -lt 8; $i++) {
        if ($bytes[$i] -ne $expected[$i]) { Fail "Invalid MSI compound-file signature: $Path" }
    }
    if ((Get-Item -LiteralPath $Path).Length -lt 4096) { Fail "MSI is implausibly small: $Path" }
}

$dumpbin = Get-Command dumpbin -ErrorAction Stop
if (-not (Test-Path -LiteralPath $RequiredResourceManifest -PathType Leaf)) { Fail "Required resource manifest is missing: $RequiredResourceManifest" }
$requiredResources = @(Get-Content -LiteralPath $RequiredResourceManifest | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith("#") })
if ($requiredResources.Count -eq 0) { Fail "Required resource manifest is empty." }
$root = (Resolve-Path -LiteralPath $DistributionDirectory).Path
$portable = Join-Path $root "windows-portable"
$exeDir = Join-Path $root "windows-exe"
$msiDir = Join-Path $root "windows-msi"
foreach ($dir in @($portable,$exeDir,$msiDir)) {
    if (-not (Test-Path -LiteralPath $dir -PathType Container)) { Fail "Required output directory is missing: $dir" }
}

$portableExe = Join-Path $portable "GPlatform.exe"
if (-not (Test-Path -LiteralPath $portableExe -PathType Leaf)) { Fail "Portable GPlatform.exe is missing." }
Assert-PE $portableExe
foreach ($resource in $requiredResources) {
    if ([IO.Path]::IsPathRooted($resource) -or $resource.Contains("..")) { Fail "Unsafe resource path in manifest: $resource" }
    $resourcePath = Join-Path $portable $resource
    if (-not (Test-Path -LiteralPath $resourcePath -PathType Leaf)) { Fail "Required portable resource is missing: $resource" }
    if ((Get-Item -LiteralPath $resourcePath).Length -le 0) { Fail "Required portable resource is empty: $resource" }
}

$exeInstallers = @(Get-ChildItem -LiteralPath $exeDir -Filter "*.exe" -File)
$msiInstallers = @(Get-ChildItem -LiteralPath $msiDir -Filter "*.msi" -File)
if ($exeInstallers.Count -ne 1) { Fail "Expected exactly one EXE installer; found $($exeInstallers.Count)." }
if ($msiInstallers.Count -ne 1) { Fail "Expected exactly one MSI installer; found $($msiInstallers.Count)." }
Assert-PE $exeInstallers[0].FullName
Assert-MSI $msiInstallers[0].FullName

$portableFiles = @(Get-ChildItem -LiteralPath $portable -File -Recurse -Force)
if ($portableFiles.Count -lt 1) { Fail "Portable payload is empty." }
foreach ($file in $portableFiles) {
    if ($file.Length -le 0) { Fail "Zero-byte portable file: $($file.FullName)" }
    if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        Fail "Portable payload contains a reparse point/link: $($file.FullName)"
    }
}
$allPortable = @($portableFiles | ForEach-Object { $_.FullName })
$portableRootNames = @{}
foreach ($file in (Get-ChildItem -LiteralPath $portable -File -Force)) {
    $portableRootNames[$file.Name.ToLowerInvariant()] = $true
}

# Inspect imports for every shipped PE module. All non-Windows dependencies
# must resolve from the portable directory itself; relying on PATH or the
# developer machine is explicitly rejected.
$system32 = Join-Path $env:WINDIR "System32"
$syswow64 = Join-Path $env:WINDIR "SysWOW64"
$modules = @($portableFiles | Where-Object { $_.Extension -match '^\.(exe|dll)$' })
if ($modules.Count -lt 1) { Fail "No PE modules found in portable payload." }

foreach ($module in $modules) {
    Assert-PE $module.FullName
    $dumpbinOutput = & $dumpbin.Source /nologo /dependents $module.FullName 2>&1
    if ($LASTEXITCODE -ne 0) { Fail "dumpbin could not inspect imports for $($module.FullName)." }
    foreach ($line in $dumpbinOutput) {
        $trimmed = "$line".Trim()
        if ($trimmed -notmatch '^[A-Za-z0-9_.+-]+\.dll$') { continue }
        $dependency = $trimmed
        if ($dependency -match '^(api-ms-win-|ext-ms-win-)') { continue }
        if ($portableRootNames.ContainsKey($dependency.ToLowerInvariant())) { continue }
        $systemCandidate1 = Join-Path $system32 $dependency
        $systemCandidate2 = Join-Path $syswow64 $dependency
        if ((Test-Path -LiteralPath $systemCandidate1 -PathType Leaf) -or
            (Test-Path -LiteralPath $systemCandidate2 -PathType Leaf)) { continue }
        Fail "Unresolved portable dependency '$dependency' imported by '$($module.Name)'."
    }
}

# Write a deterministic SHA-256 manifest only after all checks pass.
$manifestPath = Join-Path $root "distribution-manifest.sha256"
$manifestLines = foreach ($file in ($portableFiles | Sort-Object FullName)) {
    $relative = $file.FullName.Substring($root.Length).TrimStart('\','/')
    $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $relative"
}
$manifestLines += "$( (Get-FileHash -LiteralPath $exeInstallers[0].FullName -Algorithm SHA256).Hash.ToLowerInvariant() )  windows-exe/$($exeInstallers[0].Name)"
$manifestLines += "$( (Get-FileHash -LiteralPath $msiInstallers[0].FullName -Algorithm SHA256).Hash.ToLowerInvariant() )  windows-msi/$($msiInstallers[0].Name)"
[IO.File]::WriteAllLines($manifestPath, $manifestLines, [Text.UTF8Encoding]::new($false))

# Read the manifest back and verify every recorded artifact hash.
foreach ($line in $manifestLines) {
    if ($line -notmatch '^([0-9a-f]{64})  (.+)$') { Fail "Malformed generated checksum manifest." }
    $expected = $Matches[1]
    $relative = $Matches[2]
    $artifact = Join-Path $root $relative
    if (-not (Test-Path -LiteralPath $artifact -PathType Leaf)) { Fail "Manifest artifact is missing: $relative" }
    $actual = (Get-FileHash -LiteralPath $artifact -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $expected) { Fail "Checksum mismatch: $relative" }
}

Write-Host "PASS: directory structure, exact installer counts, PE/MSI signatures, non-empty portable payload, dependency closure, and SHA-256 manifest."
