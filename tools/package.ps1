# Makes the two release ZIPs from finished builds. Only what is listed here goes in.
# powershell -File tools\package.ps1 -Out FOLDER [-Runtime FOLDER with ghoulies-native.exe and ghoulies_runtime.dll] [-Models FOLDER]
param([Parameter(Mandatory)][string]$Out,[string]$Runtime,[string]$Models,[string]$Version='1.0.11')
$ErrorActionPreference='Stop'
$project=Split-Path -Parent $PSScriptRoot
if(!$Runtime){$Runtime=Join-Path $project 'build\native'}
if(!$Models){$Models=Join-Path $project 'hd-models'}
$name="Ghoulies-Remastered-$Version"
$play=[ordered]@{'recomplauncher.json'="$project\recomplauncher.json";'Ghoulies.exe'="$project\Ghoulies.exe";'Ghoulies HD Textures.exe'="$project\Ghoulies HD Textures.exe";
    'build/native/ghoulies-native.exe'="$Runtime\ghoulies-native.exe";'build/native/ghoulies_runtime.dll'="$Runtime\ghoulies_runtime.dll";
    'hd-models/cleanup.onnx'="$Models\cleanup.onnx";'hd-models/upscale.onnx'="$Models\upscale.onnx";
    'Start here.txt'="$project\release\Start here.txt";'README.md'="$project\release\README.md";'KNOWN_ISSUES.md'="$project\release\KNOWN_ISSUES.md";
    'LICENSE'="$project\LICENSE";'THIRD_PARTY.md'="$project\THIRD_PARTY.md";'docs/PORT-PROVENANCE.md'="$project\docs\PORT-PROVENANCE.md";'docs/NV2A-SOURCE-MANIFEST.json'="$project\docs\NV2A-SOURCE-MANIFEST.json"}
Get-ChildItem "$project\docs\licenses" -File | ForEach-Object { $play["docs/licenses/$($_.Name)"]=$_.FullName }
$source=[ordered]@{}
foreach($f in 'README.md','recomplauncher.json','LICENSE','THIRD_PARTY.md','telly-launcher\Build.ps1','telly-launcher\LICENSE','telly-launcher\README.md'){ $source[$f.Replace('\','/')]="$project\$f" }
foreach($d in 'native','include','docs','tools','release','telly-launcher\src','telly-launcher\recipe'){
    Get-ChildItem "$project\$d" -File -Recurse | Where-Object { $_.FullName -notmatch '__pycache__' } | Sort-Object FullName | ForEach-Object { $source[$_.FullName.Substring($project.Length+1).Replace('\','/')]=$_.FullName } }
Get-ChildItem "$project\telly-launcher\tests\*.cs" | ForEach-Object { $source["telly-launcher/tests/$($_.Name)"]=$_.FullName }
foreach($p in $source.Keys){ if($p -notmatch '\.(cpp|c|h|hpp|inc|cs|ps1|py|md|txt|tsv|json|manifest|hlsl)$' -and $p -notmatch '(^|/)LICENSE$'){ throw "Unexpected kind of file in the source: $p" } }
Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem
New-Item -ItemType Directory -Force $Out | Out-Null
$sums=foreach($z in @(@("$name-Windows-x64.zip",$name,$play),@("$name-source.zip","$name-source",$source))){
    $path=Join-Path $Out $z[0]; if(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path}
    $zip=[IO.Compression.ZipFile]::Open($path,'Create')
    try { foreach($e in $z[2].GetEnumerator()){ [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Get-Item -LiteralPath $e.Value).FullName,"$($z[1])/$($e.Key)",'Optimal') } } finally { $zip.Dispose() }
    "$((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant())  $($z[0])"
}
[IO.File]::WriteAllText((Join-Path $Out 'SHA256SUMS.txt'),(($sums -join "`n")+"`n"))
$sums
