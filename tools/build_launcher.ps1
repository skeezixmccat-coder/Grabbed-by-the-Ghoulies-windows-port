# Builds Ghoulies.exe, the launcher, beside the build folder.
$ErrorActionPreference='Stop'
$project=Split-Path -Parent $PSScriptRoot
& (Join-Path $project 'telly-launcher\Build.ps1')
Copy-Item -LiteralPath (Join-Path $project 'telly-launcher\TellyLauncher.exe') -Destination (Join-Path $project 'Ghoulies.exe') -Force
