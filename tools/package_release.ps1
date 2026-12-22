<#
.SYNOPSIS
    Assemble OpenMagic release packages into dist/.

.DESCRIPTION
    Builds three distributable zips from already-built, signed artifacts:
      - OpenMagicMouse.zip      (mouse driver + mouse tray app)
      - OpenMagicKeyboard.zip   (keyboard driver + keyboard tray app)
      - OpenMagic.zip           (everything: both drivers, service, both apps)

    Run build.bat first so the .sys/.cat/.exe files exist and are signed.

.EXAMPLE
    .\tools\package_release.ps1
#>
[CmdletBinding()]
param(
    [string]$Config = 'Debug'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bin  = Join-Path $root "build\$Config"
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist '_stage'

function Need($path) {
    if (-not (Test-Path $path)) { throw "Missing artifact: $path (run build.bat first)" }
    return $path
}

# Resolve artifacts
$mouseSys = Need (Join-Path $root 'driver\mouse\OpenMagicMouse.sys')
$mouseCat = Need (Join-Path $root 'driver\mouse\openmagicmouse.cat')
$mouseInf = Need (Join-Path $root 'driver\mouse\magicmouse.inf')
$kbSys    = Need (Join-Path $root 'driver\keyboard\OpenMagicKeyboard.sys')
$kbCat    = Need (Join-Path $root 'driver\keyboard\openmagickeyboard.cat')
$kbInf    = Need (Join-Path $root 'driver\keyboard\magickeyboard.inf')
$mouseExe = Need (Join-Path $bin 'OpenMagicMouse.exe')
$kbExe    = Need (Join-Path $bin 'OpenMagicKeyboard.exe')
$svcExe   = Need (Join-Path $bin 'OpenMagicService.exe')
$license  = Need (Join-Path $root 'LICENSE')
$readme   = Need (Join-Path $root 'README.md')
$kbdiag   = Join-Path $bin 'kbdiag.exe'   # optional keyboard diagnostic tool

if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }
New-Item -ItemType Directory -Path $dist | Out-Null

function New-Package {
    param([string]$Name, [string[]]$Files)
    $pkg = Join-Path $stage $Name
    New-Item -ItemType Directory -Path $pkg -Force | Out-Null
    foreach ($f in $Files) { Copy-Item $f $pkg }
    Copy-Item $license $pkg
    Copy-Item $readme  $pkg
    $zip = Join-Path $dist "$Name.zip"
    Compress-Archive -Path "$pkg\*" -DestinationPath $zip -Force
    Write-Host ("  {0,-22} {1,8:N0} KB" -f "$Name.zip", ((Get-Item $zip).Length / 1KB))
}

Write-Host "`nPackaging OpenMagic ($Config)..." -ForegroundColor Cyan

$kbExtra = @($kbSys, $kbCat, $kbInf, $kbExe, $svcExe)
if (Test-Path $kbdiag) { $kbExtra += $kbdiag }

New-Package 'OpenMagicMouse'    @($mouseSys, $mouseCat, $mouseInf, $mouseExe, $svcExe)
New-Package 'OpenMagicKeyboard' $kbExtra
$allFiles = @($mouseSys, $mouseCat, $mouseInf, $kbSys, $kbCat, $kbInf, $mouseExe, $kbExe, $svcExe)
if (Test-Path $kbdiag) { $allFiles += $kbdiag }
New-Package 'OpenMagic'         $allFiles

Remove-Item $stage -Recurse -Force
Write-Host "`nPackages written to: $dist" -ForegroundColor Green
Write-Host "Note: drivers are test-signed. See the README 'Driver signing' section.`n"
