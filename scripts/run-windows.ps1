# Launch CHROMA from Windows Terminal after bootstrap-windows.ps1 -Build.
[CmdletBinding()]
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$GameArgs)

$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '..'
$msysBin = Join-Path ${env:SystemDrive} 'msys64\ucrt64\bin'
$termInfo = Join-Path $msysBin '..\share\terminfo'
$game = Join-Path $root 'build-windows\chroma.exe'

if (!(Test-Path $msysBin)) { throw 'MSYS2 UCRT64 is missing. Run scripts\bootstrap-windows.ps1 first.' }
if (!(Test-Path $game)) { throw 'CHROMA is not built. Run scripts\bootstrap-windows.ps1 -Build first.' }

$env:PATH = "$msysBin;$env:PATH"
$env:TERM = 'xterm-256color'
$env:LANG = 'en_US.UTF-8'
if (Test-Path $termInfo) { $env:TERMINFO = $termInfo }
& $game @GameArgs
exit $LASTEXITCODE
