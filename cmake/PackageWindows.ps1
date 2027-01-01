[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $BuildDirectory,

    [Parameter(Mandatory = $true)]
    [string] $RequiredResourceManifest,

    [string] $OutputDirectory = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

function Stop-Package([string] $Message) {
    throw "GPlatform packaging failed: $Message"
}

$buildItem = Get-Item -LiteralPath $BuildDirectory -ErrorAction Stop
if (-not $buildItem.PSIsContainer) { Stop-Package "BuildDirectory is not a directory." }
$build = $buildItem.FullName
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $build "distribution"
}
$output = [System.IO.Path]::GetFullPath($OutputDirectory)
if ($output.StartsWith($build.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    # A distribution directory inside the build tree is allowed; only reject
    # the build root itself to avoid deleting the configured build.
    if ($output.TrimEnd([IO.Path]::DirectorySeparatorChar) -eq $build.TrimEnd([IO.Path]::DirectorySeparatorChar)) {
        Stop-Package "OutputDirectory must not equal BuildDirectory."
    }
}

$cmake = Get-Command cmake -ErrorAction Stop
$cpack = Get-Command cpack -ErrorAction Stop
$dumpbin = Get-Command dumpbin -ErrorAction Stop
$cpackConfig = Join-Path $build "CPackConfig.cmake"
if (-not (Test-Path -LiteralPath $cpackConfig -PathType Leaf)) { Stop-Package "CPackConfig.cmake is missing; configure the build first." }

$portable = Join-Path $output "windows-portable"
$exe = Join-Path $output "windows-exe"
$msi = Join-Path $output "windows-msi"
# Remove stale deliverables first: a failed new build must never leave old
# packages that could be mistaken for current successful outputs.
if (Test-Path -LiteralPath $output) {
    foreach ($name in @("windows-portable", "windows-exe", "windows-msi", "distribution-manifest.sha256")) {
        $old = Join-Path $output $name
        if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
    }
}
New-Item -ItemType Directory -Force -Path $portable, $exe, $msi | Out-Null

& $cmake.Source --install $build --config Release --component Portable --prefix $portable
if ($LASTEXITCODE -ne 0) { Stop-Package "Portable staging failed (exit code $LASTEXITCODE)." }

& $cpack.Source --config $cpackConfig -G NSIS -C Release -B $exe
if ($LASTEXITCODE -ne 0) { Stop-Package "NSIS EXE packaging failed (exit code $LASTEXITCODE)." }

& $cpack.Source --config $cpackConfig -G WIX -C Release -B $msi
if ($LASTEXITCODE -ne 0) { Stop-Package "WiX MSI packaging failed (exit code $LASTEXITCODE)." }

& (Join-Path $PSScriptRoot "TestWindowsDistribution.ps1") -DistributionDirectory $output -RequiredResourceManifest $RequiredResourceManifest
if ($LASTEXITCODE -ne 0) { Stop-Package "Distribution validation failed." }

# Destructive installer lifecycle tests are mandatory and must run inside a
# disposable clean Windows VM. The acceptance script rejects an unmarked host.
& (Join-Path $PSScriptRoot "TestWindowsAcceptance.ps1") -DistributionDirectory $output -RequiredResourceManifest $RequiredResourceManifest
if ($LASTEXITCODE -ne 0) { Stop-Package "Clean-VM acceptance tests failed." }

Write-Host "GPlatform distribution validated successfully:"
Write-Host "  Portable: $portable"
Write-Host "  EXE:      $exe"
Write-Host "  MSI:      $msi"
