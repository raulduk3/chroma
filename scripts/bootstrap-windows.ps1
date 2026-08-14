# Native Windows bootstrap for CHROMA. Run from Windows Terminal PowerShell:
# powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap-windows.ps1 -Build
[CmdletBinding()]
param(
  [switch]$Build,
  [switch]$SkipUpdate
)

$ErrorActionPreference = 'Stop'
$msysRoot = Join-Path ${env:SystemDrive} 'msys64'
$bash = Join-Path $msysRoot 'usr\bin\bash.exe'

function Invoke-Msys2([string]$Command) {
  & $script:bash -lc "export PATH=/ucrt64/bin:`$PATH; $Command"
  if ($LASTEXITCODE -ne 0) { throw "MSYS2 command failed: $Command" }
}

function ConvertTo-MsysPath([string]$Path) {
  $full = [IO.Path]::GetFullPath($Path)
  if ($full -notmatch '^(?<drive>[A-Za-z]):\\(?<tail>.*)$') {
    throw "Expected a drive-qualified Windows path: $full"
  }
  return "/$($Matches.drive.ToLower())/$($Matches.tail -replace '\\', '/')"
}

if (!(Test-Path $bash)) {
  if (!(Get-Command winget -ErrorAction SilentlyContinue)) {
    throw 'winget is unavailable. Install MSYS2 from https://www.msys2.org/, then re-run this script.'
  }
  & winget install --id MSYS2.MSYS2 --exact --source winget --accept-package-agreements --accept-source-agreements --disable-interactivity
  if ($LASTEXITCODE -ne 0) { throw 'MSYS2 installation failed.' }
}
if (!(Test-Path $bash)) { throw "MSYS2 was not found at $bash after installation." }

if (!$SkipUpdate) {
  Invoke-Msys2 'pacman -Syu --noconfirm'
  Invoke-Msys2 'pacman -Su --noconfirm'
}
Invoke-Msys2 'pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-ncurses'

if ($Build) {
  $repo = ConvertTo-MsysPath (Join-Path $PSScriptRoot '..')
  Invoke-Msys2 "cmake -S '$repo' -B '$repo/build-windows' -G Ninja && cmake --build '$repo/build-windows' && ctest --test-dir '$repo/build-windows' --output-on-failure"
}

Write-Host 'Windows dependencies are ready.'
Write-Host 'Run: .\scripts\run-windows.ps1 --mute --seed 7'
