<#
  Puts SkyLink, the PC port and your own disc files together, so a USB stick is all you need on a trip: no install, no
  Visual C++ runtime, no re-extracting the disc, and the saves stay on the stick.

  Two shapes:

      .\tools\make-portable.ps1 -To E:\SkyLink              a folder: SkyLink.exe, Game\, UserData\
      .\tools\make-portable.ps1 -To E:\SkyLink -OneFile     SkyLink.exe and SkyLink.dat, and nothing else to open

  With -OneFile the stick holds the launcher and one data file: open SkyLink.exe and it lays the game out beside itself
  the first time, then opens straight away after that. It needs exFAT or NTFS (FAT32 can't hold a file over 4 GB) and
  about twice the room, because the stick ends up holding SkyLink.dat and the game laid out from it. The game can't go
  inside SkyLink.exe itself: Windows won't load a program over 4 GiB, and a disc is 7.45 GB (src/bundle.h).

  Your disc files are yours and stay yours. This only copies them between your own drives: nothing here is uploaded,
  and .gitignore keeps game data out of the repository. See README.md, "On a USB stick".

      -NoRom     leave the disc files alone (a folder that already has them)
      -Stage     where -OneFile builds the layout before packing it; must be on the port's own drive to be free
      -Game      ssarecompiled.exe, if it isn't where SkyLink last found it
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true)][string]$To,
  [string]$Game,
  [switch]$OneFile,
  [switch]$NoRom,
  [string]$Stage
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Fail([string]$message) { Write-Host "`n$message" -ForegroundColor Red; exit 1 }
function Say([string]$message) { Write-Host $message -ForegroundColor Cyan }
function Warn([string]$message) { Write-Host "  $message" -ForegroundColor Yellow }
function Size([double]$bytes) {
  if ($bytes -lt 1MB) { return '{0:N0} KB' -f ($bytes / 1KB) }
  if ($bytes -lt 1GB) { return '{0:N0} MB' -f ($bytes / 1MB) }
  return '{0:N1} GB' -f ($bytes / 1GB)
}
function Drive([string]$path) { return (Split-Path -Qualifier $path).TrimEnd(':') }

# Robocopy says what it did in a bitmask; 8 and up are real failures.
function Copy-Tree([string]$from, [string]$into, [string[]]$extra) {
  $arguments = @($from, $into) + $extra + @('/NFL', '/NDL', '/NJH', '/NJS', '/NP', '/R:2', '/W:2')
  & robocopy.exe @arguments | Out-Null
  if ($LASTEXITCODE -ge 8) { Fail "Copying $from failed (robocopy $LASTEXITCODE)." }
  $global:LASTEXITCODE = 0
}

# A hard link costs nothing and reads as a real file, so -OneFile can stage 7.5 GB without copying it. Same volume only.
function Add-One([string]$source, [string]$dest, [bool]$link) {
  $folder = Split-Path -Parent $dest
  if (-not (Test-Path -LiteralPath $folder)) { $null = New-Item -ItemType Directory -Force -Path $folder }
  if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Force }
  if ($link) {
    try { $null = New-Item -ItemType HardLink -Path $dest -Value $source -ErrorAction Stop; return }
    catch { }  # another volume, or the filesystem won't have it
  }
  Copy-Item -LiteralPath $source -Destination $dest -Force
}

function Add-Tree([string]$from, [string]$into, [bool]$link) {
  if (-not $link) { Copy-Tree $from $into @('/E', '/J', '/DCOPY:DAT'); return }
  foreach ($folder in Get-ChildItem -LiteralPath $from -Recurse -Directory) {
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $into $folder.FullName.Substring($from.Length).TrimStart('\'))
  }
  $count = 0
  foreach ($file in Get-ChildItem -LiteralPath $from -Recurse -File) {
    Add-One $file.FullName (Join-Path $into $file.FullName.Substring($from.Length).TrimStart('\')) $true
    $count++
  }
  Write-Host "  $count files linked, nothing copied"
}

# ---------------------------------------------------------------------------------------------
$root = Split-Path -Parent $PSScriptRoot
$launcher = Join-Path $root 'SkyLink.exe'
if (-not (Test-Path -LiteralPath $launcher)) { Fail "SkyLink.exe isn't in $root. Run build.bat first." }

if (-not $Game) {
  $ini = Join-Path $env:LOCALAPPDATA 'SkyLink\skylink.ini'
  if (Test-Path -LiteralPath $ini) {
    $line = Select-String -LiteralPath $ini -Pattern '^game=(.+)$' | Select-Object -First 1
    if ($line) { $Game = $line.Matches[0].Groups[1].Value }
  }
}
if (-not $Game) { $Game = 'C:\SSARecomp\out\build\win-amd64-release\ssarecompiled.exe' }
if (-not (Test-Path -LiteralPath $Game)) { Fail "ssarecompiled.exe isn't at $Game. Pass -Game <path to it>." }
$Game = (Resolve-Path -LiteralPath $Game).Path
$exeFolder = Split-Path -Parent $Game

# The game's own folder: the nearest one at or above the exe holding rom\default.xex, as SkyLink looks for it.
$gameFolder = $null
for ($folder = $exeFolder; $folder; $folder = Split-Path -Parent $folder) {
  if (Test-Path -LiteralPath (Join-Path $folder 'rom\default.xex')) { $gameFolder = $folder; break }
}
if (-not $gameFolder) { Fail "No rom\default.xex was found at or above $exeFolder. Set the port up first." }
$rom = Join-Path $gameFolder 'rom'

$null = New-Item -ItemType Directory -Force -Path $To
$To = (Resolve-Path -LiteralPath $To).Path
foreach ($forbidden in @($root, $gameFolder)) {
  if ($To -eq $forbidden -or $To.StartsWith($forbidden + [IO.Path]::DirectorySeparatorChar, 'OrdinalIgnoreCase')) {
    Fail "$To is inside $forbidden. Pick a folder on the stick instead."
  }
}

$romBytes = 0
if (-not $NoRom) {
  Say 'Measuring the disc files...'
  $measured = (Get-ChildItem -LiteralPath $rom -Recurse -File | Measure-Object -Property Length -Sum).Sum
  if ($measured) { $romBytes = $measured }
}

# ---------------------------------------------------------------------------------------------
# Where the layout is built: the stick itself, or a staging folder that -OneFile packs and throws away.
$link = $false
if ($OneFile) {
  if (-not $Stage) { $Stage = Join-Path $env:TEMP 'SkyLink-stage' }
  if (Test-Path -LiteralPath $Stage) { Remove-Item -LiteralPath $Stage -Recurse -Force }
  $null = New-Item -ItemType Directory -Force -Path $Stage
  $Stage = (Resolve-Path -LiteralPath $Stage).Path
  $build = $Stage
  $link = (Drive $Stage) -eq (Drive $rom)
} else {
  $build = $To
}
$target = Join-Path $build 'Game'

# ---------------------------------------------------------------------------------------------
$free = (Get-PSDrive -Name (Drive $To)).Free
$want = $romBytes + 200MB
if ($OneFile) { $want = $romBytes + 400MB }   # the bundle only; laying it out wants about as much again
if ($free -lt $want) {
  Fail ("The stick has {0} free; this needs about {1}. Free some space, or use -NoRom." -f (Size $free), (Size $want))
}
if ($OneFile) {
  $volume = Get-CimInstance Win32_LogicalDisk -Filter ("DeviceID='{0}:'" -f (Drive $To)) -ErrorAction SilentlyContinue
  if ($volume -and $volume.FileSystem -eq 'FAT32' -and $romBytes -gt 4GB) {
    Fail ("{0}: is FAT32, which can't hold a file over 4 GB, and SkyLink.dat would be about {1}.`n" +
          "Format the stick as exFAT, or leave out -OneFile and use the folder." -f (Drive $To), (Size $romBytes))
  }
  if ($free -lt ($romBytes * 2 + 600MB)) {
    Warn ("{0} free. SkyLink.dat fits, but laying the game out beside it wants about {1} in all." -f (Size $free), (Size ($romBytes * 2 + 600MB)))
    Warn "You can delete SkyLink.dat afterwards: the folder it leaves works on its own."
  }
}

Say "SkyLink      $root"
Say "the port     $exeFolder"
Say "disc files   $rom"
if (-not $NoRom) { Say "             $(Size $romBytes)" }
if ($OneFile) { Say "staging      $build" }
Say "the stick    $To  ($(Size $free) free)"
Write-Host ''

# ---------------------------------------------------------------------------------------------
Say 'The port...'
foreach ($file in Get-ChildItem -LiteralPath $exeFolder -File | Where-Object { $_.Name -eq 'ssarecompiled.exe' -or $_.Extension -eq '.dll' }) {
  Add-One $file.FullName (Join-Path $target $file.Name) $link
}
foreach ($name in @('ssarecomp.toml', 'LICENSE.txt', 'THIRD-PARTY-LICENSES.txt')) {
  $file = Join-Path $exeFolder $name
  if (Test-Path -LiteralPath $file) { Add-One $file (Join-Path $target $name) $false }
}

# The Visual C++ runtime, so a PC with nothing installed still runs it.
$redist = Join-Path $gameFolder 'installer\redist'
if (Test-Path -LiteralPath $redist) {
  Say 'The Visual C++ runtime...'
  foreach ($name in @('msvcp140.dll', 'msvcp140_atomic_wait.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')) {
    $file = Join-Path $redist $name
    if (Test-Path -LiteralPath $file) { Add-One $file (Join-Path $target $name) $link }
  }
} else {
  Warn "$redist isn't there: the stick will need the Visual C++ 2015-2022 runtime on the PC."
}

if (-not $NoRom) {
  Say "Your disc files ($(Size $romBytes))..."
  Add-Tree $rom (Join-Path $target 'rom') $link
}

Say 'SkyLink...'
# With -OneFile the launcher goes on the stick itself, not into the data beside it: it is the thing you open, and it must
# not be asked to write over itself while it lays the rest out.
$launcherInto = $build
if ($OneFile) { $launcherInto = $To }
Add-One $launcher (Join-Path $launcherInto 'SkyLink.exe') $false
$null = New-Item -ItemType Directory -Force -Path (Join-Path $build 'UserData')
# A bundle carries files, not empty folders, so give UserData something to keep it on the stick from the start.
[IO.File]::WriteAllText((Join-Path $build 'UserData\READ ME.txt'),
  "What the game writes while you play: saves, your Skylanders, pictures and HD textures.`r`nIt all stays on the stick, so the PC you plug into is left as it was.`r`n")

# skylink.ini beside SkyLink.exe is what turns portable mode on. The game is kept relative, so the stick works
# whatever drive letter the next PC gives it.
$settings = [ordered]@{
  'game'                  = 'Game\ssarecompiled.exe'
  'find_internet_address' = '1'
  'music_volume'          = '60'
  'music_muted'           = '0'
  'own_game'              = '0'
  'welcomed'              = '1'
}
$mine = Join-Path $env:LOCALAPPDATA 'SkyLink\skylink.ini'
if (Test-Path -LiteralPath $mine) {
  foreach ($line in Get-Content -LiteralPath $mine) {
    if ($line -match '^([a-z_]+)=(.*)$' -and $Matches[1] -ne 'game' -and $settings.Contains($Matches[1])) {
      $settings[$Matches[1]] = $Matches[2]
    }
  }
}
$lines = foreach ($key in $settings.Keys) { "$key=$($settings[$key])" }
# .NET writes UTF-8 without a byte-order mark; Set-Content -Encoding utf8 adds one here and SkyLink would
# read it as part of the first setting's name.
[IO.File]::WriteAllLines((Join-Path $build 'skylink.ini'), [string[]]$lines)

$note = @"
SkyLink on a stick.

Open SkyLink.exe. It finds the game in Game\ and keeps everything it writes here, so the PC you plug
into is left as it was: saves, Skylanders and HD textures all live in UserData\.

  SkyLink.exe     open this
  skylink.ini     the settings. It being here is what keeps SkyLink on the stick
  Game\           the PC port and, in rom\, the files from YOUR OWN Xbox 360 disc
  UserData\       saves, figures, pictures, HD textures

The disc files in Game\rom are yours. Don't pass this stick or those files on.
"@
[IO.File]::WriteAllText((Join-Path $build 'READ ME.txt'), $note)

# ---------------------------------------------------------------------------------------------
if ($OneFile) {
  $packer = Join-Path $root 'build\SkyLinkBundle.exe'
  if (-not (Test-Path -LiteralPath $packer)) { Fail "build\SkyLinkBundle.exe isn't there. Run build.bat first." }
  $data = Join-Path $To 'SkyLink.dat'
  Write-Host ''
  Say "Packing. This writes $(Size $romBytes) to the stick, so give it a while."
  Write-Host ''
  & $packer $Stage $data
  $packed = $LASTEXITCODE
  Remove-Item -LiteralPath $Stage -Recurse -Force -ErrorAction SilentlyContinue
  if ($packed -ne 0) { Fail 'Packing failed. Whatever it had written is on the stick; delete it and try again.' }
  Write-Host ''
  Say 'On the stick now:'
  foreach ($file in Get-ChildItem -LiteralPath $To -File | Sort-Object Name) {
    Write-Host ("  {0,-16} {1}" -f $file.Name, (Size $file.Length))
  }
  Write-Host ''
  Write-Host 'Open SkyLink.exe. The first time it lays the game out beside itself, with a bar to watch;' -ForegroundColor Green
  Write-Host 'after that it opens straight away.' -ForegroundColor Green
  exit 0
}

Write-Host ''
Say "Done: $To"
Write-Host 'Plug it in anywhere and open SkyLink.exe. Any drive letter works.' -ForegroundColor Green
if ($NoRom) { Warn 'The disc files were left as they were (-NoRom).' }
