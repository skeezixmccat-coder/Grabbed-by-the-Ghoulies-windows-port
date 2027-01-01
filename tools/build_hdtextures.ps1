$ErrorActionPreference='Stop'
$project=Split-Path -Parent $PSScriptRoot
$net=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$winmd=Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\UnionMetadata\10.*\Windows.winmd" | Sort-Object FullName | Select-Object -Last 1
if(!$winmd){throw 'The Windows SDK is required (Windows.winmd).'}
$out=Join-Path $project 'Ghoulies HD Textures.exe'
& "$net\csc.exe" /nologo /unsafe /target:winexe /platform:x64 /optimize+ /codepage:65001 /utf8output "/win32manifest:$project\native\hdtextures\App.manifest" "/reference:$($winmd.FullName)" /reference:System.Runtime.WindowsRuntime.dll "/reference:$net\System.Runtime.dll" /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:System.Web.Extensions.dll "/out:$out" (Get-ChildItem "$project\native\hdtextures\*.cs").FullName
if($LASTEXITCODE -ne 0){throw 'HD texture tool build failed'}
Get-FileHash -LiteralPath $out -Algorithm SHA256 | Select-Object -ExpandProperty Hash
