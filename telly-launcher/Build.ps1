# Builds the launcher. -Defaults FILE takes the amounts behind "HD" and "Reset to default" from a launcher-settings.json.
# -Tests runs the checks: GHOULIES_TEST_GAME must name a game folder whose launcher-settings.json points to a supported disc image.
param([switch]$Tests,[string]$Defaults)
$ErrorActionPreference='Stop'
$compiler=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if(!(Test-Path -LiteralPath $compiler)){throw '.NET Framework 4.x C# compiler is required (included with supported Windows).'}
Push-Location -LiteralPath $PSScriptRoot
try {
    $flags=@('/nologo','/platform:x64','/optimize+','/codepage:65001','/utf8output','/reference:System.Windows.Forms.dll','/reference:System.Drawing.dll','/reference:System.Web.Extensions.dll','/win32manifest:src\Telly.manifest','/resource:recipe\ASSETS.tsv,ASSETS.tsv','/resource:recipe\MEMBERS.tsv,MEMBERS.tsv','/resource:recipe\defaults.txt,defaults.txt')
    $code=@('src\*.cs','..\native\hdtextures\Disc.cs')
    if($Defaults){
        $mine=Get-Content -Raw -LiteralPath $Defaults | ConvertFrom-Json
        (Get-Content recipe\defaults.txt) | ForEach-Object { $k=($_ -split '=')[0]; if($_ -notmatch '^#' -and $mine.$k -and !($k -eq 'RayBounce' -and $mine.$k -eq 0)){ "$k=$($mine.$k)" } elseif($_ -notmatch '^#' -and $k -ne 'RayBounce'){ "$k=0" } else {$_} } | Set-Content -Encoding ascii recipe\defaults.txt
        Get-Content recipe\defaults.txt
    }
    & $compiler @flags /target:winexe /out:TellyLauncher.exe @code
    if($LASTEXITCODE -ne 0){throw 'Launcher compilation failed.'}
    Get-FileHash -LiteralPath '.\TellyLauncher.exe'
    if($Tests){
        & $compiler /nologo /target:exe /out:tests\Dummy.exe tests\Dummy.cs
        if($LASTEXITCODE -ne 0){throw 'Dummy compilation failed.'}
        & $compiler @flags /target:exe /main:Checks /out:TellyChecks.exe @code tests\Checks.cs
        if($LASTEXITCODE -ne 0){throw 'Checks compilation failed.'}
        $quiet='..\..\lab\tools\hiddendesk.py'   # on a desktop of their own, where there is one, so the windows never take the focus
        if(Test-Path -LiteralPath $quiet){ python $quiet $PSScriptRoot "$PSScriptRoot\TellyChecks.exe" } else { & .\TellyChecks.exe | Out-Null }
        Get-Content evidence\checks.txt
    }
} finally { Pop-Location }
