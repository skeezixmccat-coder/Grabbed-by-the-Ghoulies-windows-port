param([switch]$BuildOnly)
$ErrorActionPreference='Stop'
$project=Split-Path -Parent $PSScriptRoot
$out=Join-Path $project 'build\native-tests'
$stamp=[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')
$evidence=Join-Path $project ('evidence\native-nv2a-'+$stamp)
New-Item -ItemType Directory -Force -Path $out,$evidence | Out-Null
& (Join-Path $PSScriptRoot 'enter_compiler.ps1') -Arch x86
Push-Location $out
try {
    $source=Join-Path $project 'native\tests\nv2a_registers.cpp'
    $gl=Join-Path $project 'native\runtime\nv2a_gl'
    $sources=@($source,(Join-Path $gl 'nv2a_shaders.cpp'),(Join-Path $gl 'nv2a_vsh.cpp'),(Join-Path $gl 'nv2a_psh.cpp'),(Join-Path $gl 'swizzle.cpp'))
    & cl /nologo /W3 /O2 /std:c++20 /EHs /MT /wd4244 /wd4267 /wd4018 /wd4305 /wd4996 /D_CRT_SECURE_NO_WARNINGS $sources /Fe:nv2a_registers_test.exe /link opengl32.lib gdi32.lib user32.lib *> (Join-Path $evidence 'build.log')
    if($LASTEXITCODE -ne 0){ Get-Content (Join-Path $evidence 'build.log') -Tail 15; throw 'NV2A fixture build failed' }
    if ($BuildOnly) {return}
    & .\nv2a_registers_test.exe *> (Join-Path $evidence 'test.log')
    if($LASTEXITCODE -ne 0){ Get-Content (Join-Path $evidence 'test.log'); throw 'NV2A fixture failed' }
    Get-Content (Join-Path $evidence 'test.log')
    $files=@((Join-Path $project 'native\tests\ray_grid_test.inc'),(Join-Path $project 'native\tests\ray_room_test.inc'))+@(Get-ChildItem $gl -File | Select-Object -ExpandProperty FullName)+@($source,(Join-Path $project 'native\tests\resolution_tests.inc'),$PSCommandPath,(Join-Path $out 'nv2a_registers_test.exe'))
    $files | ForEach-Object { Get-FileHash -LiteralPath $_ -Algorithm SHA256 } | Select-Object Path,Hash | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $evidence 'hashes.json')
    Write-Output "Evidence: $evidence"
} finally { Pop-Location }
