# Run only on a fresh Windows Actions VM. No original games, mods or player files are needed.
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Zip)
$ErrorActionPreference = 'Stop'
$app = Join-Path $env:LOCALAPPDATA 'Programs\OpenXcom3D'
$player = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'OpenXcom3D'
$menu = Join-Path ([Environment]::GetFolderPath('Programs')) 'OpenXcom3D'
$desktop = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) 'OpenXcom3D.lnk'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenXcom3D'
if ($env:GITHUB_ACTIONS -ne 'true' -or ($app,$player,$menu,$desktop,$key | Where-Object { Test-Path $_ })) {
    throw 'The installer check needs a clean CI account.'
}

function Check([bool]$ok, [string]$what) {
    if (!$ok) { throw $what }
    Write-Host "ok    $what"
}
function Run-Setup([string]$exe, [string]$arguments, [bool]$success = $true) {
    $p = Start-Process $exe -ArgumentList $arguments -PassThru
    if (!$p.WaitForExit(90000)) { throw "Timeout: $exe" }
    Check (($p.ExitCode -eq 0) -eq $success) "$exe $arguments (exit $($p.ExitCode))"
}
function Fixture([string]$path, [string]$value = 'sentinel') {
    [IO.Directory]::CreateDirectory((Split-Path $path)) | Out-Null
    [IO.File]::WriteAllText($path, $value)
}
function Launch([string]$bat, [string]$expected) {
    $p = Start-Process cmd.exe -WorkingDirectory $app -ArgumentList "/d /c $bat <NUL" -WindowStyle Hidden -PassThru
    if (!$p.WaitForExit(30000)) { throw "Timeout: $bat" }
    for ($i=0; $i -lt 30 -and !(Test-Path "$player\$expected"); $i++) { Start-Sleep 1 }
    Check ($p.ExitCode -eq 0 -and (Test-Path "$player\$expected")) "$bat uses Documents for $expected"
    Get-Process openxcom -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 1
}

$work = Join-Path $env:RUNNER_TEMP 'Živa (old version)'
Expand-Archive -LiteralPath $Zip -DestinationPath $work
$old = (Get-ChildItem $work -Directory | Select-Object -First 1).FullName
Check (!(Test-Path "$old\installed.flag")) 'Portable ZIP has no install marker'
Run-Setup $Setup "/S /IMPORT=`"$work`"" $false
Check (!(Test-Path $app)) 'Invalid import rejected before installing'
Run-Setup $Setup '/S'
Check ((Get-FileHash "$old\bin\openxcom.exe").Hash -eq (Get-FileHash "$app\bin\openxcom.exe").Hash) 'Identical ZIP and installed executable'
Check ((Test-Path "$app\data\standard\OpenXcom3D\metadata.yml") -and (Test-Path "$player\mods")) 'Bundled mod and player mods are separate'
Check ((Get-ItemProperty $key).InstallLocation -eq $app) 'Per-user uninstall entry'
$shell = New-Object -ComObject WScript.Shell
foreach ($link in @{'OpenXcom3D'="$app\play.bat";'Play TWoTS'="$app\Play-TWoTS.bat";'Open Mods Folder'="$player\mods"}.GetEnumerator()) {
    Check ($shell.CreateShortcut("$menu\$($link.Key).lnk").TargetPath -eq $link.Value) "Shortcut $($link.Key)"
}
foreach ($game in 'UFO','TFTD') {
    foreach ($part in 'GEODATA','GEOGRAPH','MAPS','UFOGRAPH') { Fixture "$player\$game\$part\sample" }
}
Launch 'play.bat' 'openxcom.log'
Fixture "$player\mods\TWoTS\metadata.yml" "name: TWoTS`nid: TWoTS`nmaster: xcom2`nversion: 1.0`n"
Launch 'Play-TWoTS.bat' 'twots\options.cfg'
Check (!(Test-Path "$app\user")) 'Installed launch did not create a portable profile'

# Profile conflicts and junctions are intentional. Never import a second engine or a partial mod.
Fixture "$app\keep.txt"
Fixture "$player\xcom1\keep.sav" 'current'
Fixture "$player\mods\Existing\metadata.yml" 'current'
Fixture "$old\user\xcom1\keep.sav" 'old'
Fixture "$old\user\mods\Existing\metadata.yml" 'old'
Fixture "$old\user\mods\Existing\mixed.rul"
Fixture "$old\user\mods\OpenXcom3D\metadata.yml"
Fixture "$old\user\mods\OpenXcom3D.zip"
Fixture "$old\user\mods\Mod Ž\metadata.yml"
Fixture "$old\user\mods\Mod Ž\Ruleset\test.rul"
Fixture "$old\user\mods\Addon.zip"
Fixture "$old\user\mods\no-metadata\test.rul"
Fixture "$old\user\options.cfg" 'old'
Fixture "$old\user\battle.cfg"
Fixture "$old\user\xcom1\extra.cfg"
Fixture "$work\outside\secret.sav"
New-Item -ItemType Junction -Path "$old\user\linked" -Target "$work\outside" | Out-Null
$imports = 'xcom1\Živa.sav','xcom2\quick.asav','xcom2-twots\auto.asav','Piratez\ship.sav'
foreach ($file in $imports) { Fixture "$old\user\$file" }
$opts = (Get-FileHash "$player\options.cfg").Hash
$twots = (Get-FileHash "$player\twots\options.cfg").Hash
$lock = [IO.File]::OpenRead("$app\bin\openxcom.exe")
try { Run-Setup $Setup '/S' $false } finally { $lock.Dispose() }
Check ((Test-Path "$app\installed.flag") -and (Test-Path "$app\bin\openxcom.exe")) 'In-use upgrade refused'
Run-Setup $Setup "/S /IMPORT=`"$old`""
foreach ($file in ($imports + @('mods\Mod Ž\Ruleset\test.rul','mods\Addon.zip'))) {
    Check ((Test-Path "$old\user\$file") -and (Get-Content -Raw -LiteralPath "$player\$file") -eq 'sentinel') "Copied $file, retained source"
}
foreach ($file in 'mods\Existing\mixed.rul','mods\OpenXcom3D','mods\OpenXcom3D.zip','mods\no-metadata','linked','battle.cfg','xcom1\extra.cfg') {
    Check (!(Test-Path "$player\$file")) "Skipped $file"
}
Run-Setup $Setup '/S'
Run-Setup "$app\Uninstall.exe" "/S _?=$app"
Check (!(Test-Path $key) -and !(Test-Path $menu) -and !(Test-Path "$app\bin\openxcom.exe")) 'Unregistered and removed the game'
Check ((Test-Path "$app\keep.txt") -and (Test-Path "$player\UFO\GEODATA\sample")) 'Preserved unowned file and original data'
Check ((Get-FileHash "$player\options.cfg").Hash -eq $opts -and (Get-FileHash "$player\twots\options.cfg").Hash -eq $twots) 'Settings survived import, update and uninstall'
Check ((Get-Content -Raw "$player\xcom1\keep.sav") -eq 'current' -and (Get-Content -Raw "$player\mods\Existing\metadata.yml") -eq 'current') 'Existing save and mod won conflicts'
Check ((Get-Content -Raw "$old\user\xcom1\keep.sav") -eq 'old') 'Portable source unchanged'
