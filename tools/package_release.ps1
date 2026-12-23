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
$cert     = Need (Join-Path $root 'installer\OpenMagicTest.cer')  # public test cert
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
    Copy-Item $cert    $pkg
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

# --- Build the one-click installer if NSIS is available ---------------------
$makensis = $null
foreach ($p in @(
        "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
        "$env:ProgramFiles\NSIS\makensis.exe")) {
    if ($p -and (Test-Path $p)) { $makensis = $p; break }
}
if (-not $makensis) {
    $cmd = Get-Command makensis -ErrorAction SilentlyContinue
    if ($cmd) { $makensis = $cmd.Source }
}

if ($makensis) {
    $nsi = Join-Path $root 'installer\OpenMagic.nsi'
    Write-Host "Building installer with NSIS..." -ForegroundColor Cyan
    & $makensis /V2 "/DBIN_DIR=..\build\$Config" $nsi
    if ($LASTEXITCODE -eq 0) {
        $setup = Join-Path $root "installer\OpenMagic-1.1.0.0-Setup.exe"
        if (Test-Path $setup) {
            Copy-Item $setup $dist -Force
            Write-Host ("  {0,-22} {1,8:N0} KB" -f 'OpenMagic-Setup.exe', ((Get-Item $setup).Length / 1KB))
        }
    } else {
        Write-Warning "makensis returned $LASTEXITCODE; installer not built."
    }
} else {
    Write-Host "NSIS not found; skipping installer (install it to produce Setup.exe)." -ForegroundColor DarkYellow
}

Write-Host "`nPackages written to: $dist" -ForegroundColor Green
Write-Host "Note: drivers are test-signed. See the README 'Driver signing' section.`n"
