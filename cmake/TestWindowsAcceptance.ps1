[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][string]$DistributionDirectory,
 [Parameter(Mandatory=$true)][string]$RequiredResourceManifest,
 [string]$InstalledExecutable="$env:ProgramFiles\GPlatform\GPlatform.exe"
)
$ErrorActionPreference="Stop"
Set-StrictMode -Version Latest
function Fail([string]$m){throw "GPlatform acceptance FAILED: $m"}
function AssertFile([string]$p){if(!(Test-Path -LiteralPath $p -PathType Leaf)){Fail "Missing file: $p"};if((Get-Item -LiteralPath $p).Length -eq 0){Fail "Empty file: $p"}}
function LaunchCheck([string]$p,[string]$wd){
 AssertFile $p
 $proc=Start-Process -FilePath $p -WorkingDirectory $wd -PassThru
 Start-Sleep -Seconds 10
 $proc.Refresh()
 if($proc.HasExited){Fail "Application failed startup stability check: $p exit=$($proc.ExitCode)"}
 Stop-Process -Id $proc.Id -Force
}
function Msi([string[]]$a,[string]$label){
 $p=Start-Process -FilePath "$env:WINDIR\System32\msiexec.exe" -ArgumentList $a -Wait -PassThru
 if($p.ExitCode -notin @(0,3010)){Fail "$label failed: $($p.ExitCode)"}
}
function AssertValidatorRejects([string]$Fixture,[string]$Label){
 $validator=Join-Path $PSScriptRoot "TestWindowsDistribution.ps1"
 $p=Start-Process -FilePath "powershell.exe" -ArgumentList @("-NoProfile","-ExecutionPolicy","Bypass","-File",$validator,"-DistributionDirectory",$Fixture,"-RequiredResourceManifest",$RequiredResourceManifest) -Wait -PassThru
 if($p.ExitCode -eq 0){Fail "Distribution validator accepted negative fixture: $Label"}
}
$root=(Resolve-Path -LiteralPath $DistributionDirectory).Path
$portable=Join-Path $root "windows-portable"
$exeFiles=@(Get-ChildItem (Join-Path $root "windows-exe") -Filter "*.exe" -File)
$msiFiles=@(Get-ChildItem (Join-Path $root "windows-msi") -Filter "*.msi" -File)
if($exeFiles.Count -ne 1 -or $msiFiles.Count -ne 1){Fail "Exactly one EXE and MSI are required."}
if($env:GPLATFORM_CLEAN_WINDOWS_VM -ne "1"){Fail "Installer tests require a disposable clean Windows VM; set GPLATFORM_CLEAN_WINDOWS_VM=1 there."}
if(!(Test-Path -LiteralPath $RequiredResourceManifest -PathType Leaf)){Fail "Required resource manifest missing."}
$resources=@(Get-Content $RequiredResourceManifest | ForEach-Object {$_.Trim()} | Where-Object {$_ -and !$_.StartsWith("#")})
if($resources.Count -eq 0){Fail "Required resource manifest is empty."}

$p=Start-Process -FilePath $exeFiles[0].FullName -ArgumentList "/S" -Wait -PassThru
if($p.ExitCode -ne 0){Fail "EXE install failed: $($p.ExitCode)"}
LaunchCheck $InstalledExecutable (Split-Path -Parent $InstalledExecutable)
$uninstaller=Join-Path (Split-Path -Parent $InstalledExecutable) "Uninstall.exe"
AssertFile $uninstaller
$p=Start-Process -FilePath $uninstaller -ArgumentList "/S" -Wait -PassThru
if($p.ExitCode -ne 0 -or (Test-Path -LiteralPath $InstalledExecutable)){Fail "EXE uninstall failed."}

$wi=New-Object -ComObject WindowsInstaller.Installer
$db=$wi.OpenDatabase($msiFiles[0].FullName,0)
$v=$db.OpenView("SELECT Value FROM Property WHERE Property='ProductCode'")
$v.Execute();$rec=$v.Fetch()
if($null -eq $rec){Fail "MSI ProductCode missing."}
$code=[string]$rec.StringData(1)
Msi @("/i",('"' + $msiFiles[0].FullName + '"'),"/qn","/norestart") "MSI install"
AssertFile $InstalledExecutable
Msi @("/fa",$code,"/qn","/norestart") "MSI repair"
LaunchCheck $InstalledExecutable (Split-Path -Parent $InstalledExecutable)
Msi @("/x",$code,"/qn","/norestart") "MSI uninstall"
if(Test-Path -LiteralPath $InstalledExecutable){Fail "MSI uninstall left application behind."}

$adapters=@(Get-NetAdapter | Where-Object {$_.Status -eq "Up"})
if($adapters.Count -ne 0){Fail "Offline test requires all network adapters disconnected."}
$temp=Join-Path $env:TEMP ("GPlatformAcceptance-"+[guid]::NewGuid().ToString("N"))
$copy=Join-Path $temp "portable"
New-Item -ItemType Directory $temp | Out-Null
try{
 Copy-Item -LiteralPath $portable -Destination $copy -Recurse
 foreach($r in $resources){AssertFile (Join-Path $copy $r)}
 LaunchCheck (Join-Path $copy "GPlatform.exe") $copy
 $negativeRoot=Join-Path $temp "negative-resource"
 Copy-Item -LiteralPath $root -Destination $negativeRoot -Recurse
 $negativePortable=Join-Path $negativeRoot "windows-portable"
 Remove-Item -LiteralPath (Join-Path $negativePortable $resources[0]) -Force
 AssertValidatorRejects $negativeRoot "missing required resource"
 Remove-Item -LiteralPath $negativeRoot -Recurse -Force

 $negativeRoot=Join-Path $temp "negative-corruption"
 Copy-Item -LiteralPath $root -Destination $negativeRoot -Recurse
 $negativeExe=Join-Path $negativeRoot "windows-portable\GPlatform.exe"
 $s=[IO.File]::OpenWrite($negativeExe);try{$s.Position=0;$s.WriteByte(0);$s.WriteByte(0)}finally{$s.Dispose()}
 AssertValidatorRejects $negativeRoot "corrupted portable executable"
 Remove-Item -LiteralPath $negativeRoot -Recurse -Force

 $dll=Get-ChildItem -LiteralPath $copy -Filter "*.dll" -File | Select-Object -First 1
 if($null -ne $dll){
  $dumpbin=Get-Command dumpbin -ErrorAction Stop
  $imports=@(& $dumpbin.Source /nologo /dependents (Join-Path $copy "GPlatform.exe") 2>&1)
  if($LASTEXITCODE -ne 0){Fail "Could not inspect imports for missing-DLL negative test."}
  $imported=@($imports | ForEach-Object {"$_".Trim()} | Where-Object {$_ -ieq $dll.Name}).Count -gt 0
  if($imported){
   $negativeRoot=Join-Path $temp "negative-dll"
   Copy-Item -LiteralPath $root -Destination $negativeRoot -Recurse
   Remove-Item -LiteralPath (Join-Path $negativeRoot "windows-portable\$($dll.Name)") -Force
   AssertValidatorRejects $negativeRoot "missing imported DLL"
   Remove-Item -LiteralPath $negativeRoot -Recurse -Force
  }
 }
}finally{if(Test-Path $temp){Remove-Item $temp -Recurse -Force}}
Write-Host "PASS: EXE install/uninstall; MSI install/repair/uninstall; installed startup; offline portable startup; portable-only copy; missing-resource and corruption mutations."
