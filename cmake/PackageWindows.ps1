[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $BuildDirectory,

    [string] $OutputDirectory = ""
)

$ErrorActionPreference = "Stop"

$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $build "distribution"
}
$output = [System.IO.Path]::GetFullPath($OutputDirectory)

$cmake = Get-Command cmake -ErrorAction Stop
$cpack = Get-Command cpack -ErrorAction Stop

$portable = Join-Path $output "windows-portable"
$exe = Join-Path $output "windows-exe"
$msi = Join-Path $output "windows-msi"

New-Item -ItemType Directory -Force -Path $portable, $exe, $msi | Out-Null

# Stage the portable component directly from the build tree. It is independent
# of the EXE/MSI installer outputs and contains the executable plus discovered
# non-system runtime DLL dependencies.
& $cmake.Source --install $build --config Release --component Portable --prefix $portable
if ($LASTEXITCODE -ne 0) {
    throw "Portable staging failed (exit code $LASTEXITCODE)."
}
if (-not (Test-Path -LiteralPath (Join-Path $portable "GPlatform.exe") -PathType Leaf)) {
    throw "Portable staging did not produce windows-portable/GPlatform.exe."
}

# Produce the two installer formats into separate output directories. NSIS
# supplies the EXE installer; WiX supplies the MSI installer. Neither is used
# as an input to portable staging.
& $cpack.Source --config (Join-Path $build "CPackConfig.cmake") -G NSIS -C Release -B $exe
if ($LASTEXITCODE -ne 0) {
    throw "Windows EXE (NSIS) packaging failed. Install NSIS and retry."
}

& $cpack.Source --config (Join-Path $build "CPackConfig.cmake") -G WIX -C Release -B $msi
if ($LASTEXITCODE -ne 0) {
    throw "Windows MSI (WiX) packaging failed. Install the supported WiX Toolset and retry."
}

$exeInstaller = Get-ChildItem -LiteralPath $exe -Filter "*.exe" -File | Select-Object -First 1
$msiInstaller = Get-ChildItem -LiteralPath $msi -Filter "*.msi" -File | Select-Object -First 1
if ($null -eq $exeInstaller) { throw "No EXE installer was generated." }
if ($null -eq $msiInstaller) { throw "No MSI installer was generated." }

Write-Host "GPlatform distribution outputs:"
Write-Host "  Portable: $portable"
Write-Host "  EXE:      $($exeInstaller.FullName)"
Write-Host "  MSI:      $($msiInstaller.FullName)"
