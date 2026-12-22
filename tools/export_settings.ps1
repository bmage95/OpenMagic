<#
.SYNOPSIS
    Export current OpenMagic settings to a JSON file.

.DESCRIPTION
    Reads all OpenMagic configuration from HKCU\SOFTWARE\OpenMagic and
    exports it to a JSON file for backup or transfer to another machine.

.PARAMETER Path
    Output JSON file path. Defaults to OpenMagic_settings_<date>.json
    in the current directory.

.PARAMETER Verbose
    Show detailed output.

.EXAMPLE
    .\export_settings.ps1
    .\export_settings.ps1 -Path C:\backup\openmagic.json
#>
[CmdletBinding()]
param(
    [string]$Path
)

$ErrorActionPreference = 'Stop'

if (-not $Path) {
    $timestamp = Get-Date -Format 'yyyyMMdd_HHmmss'
    $Path = Join-Path (Get-Location) "OpenMagic_settings_$timestamp.json"
}

Write-Host ''
Write-Host '╔══════════════════════════════════════════════════════╗'
Write-Host '║   OpenMagic — Export Settings                       ║'
Write-Host '╚══════════════════════════════════════════════════════╝'
Write-Host ''

$export = @{
    exportDate    = (Get-Date -Format 'o')
    exportVersion = '1.0'
    sections      = @{}
}

$regPaths = @{
    'MouseUserSettings'    = 'HKCU:\SOFTWARE\OpenMagic\MagicMouse\UserSettings'
    'MouseEngineSettings'  = 'HKCU:\SOFTWARE\OpenMagic\MagicMouse\EngineSettings'
    'KeyboardSettings'     = 'HKCU:\SOFTWARE\OpenMagic\MagicKeyboard'
}

foreach ($section in $regPaths.GetEnumerator()) {
    $sectionName = $section.Key
    $regPath     = $section.Value

    Write-Host "── $sectionName ──" -ForegroundColor Cyan

    if (-not (Test-Path $regPath)) {
        Write-Host "  Key not found: $regPath" -ForegroundColor DarkGray
        $export.sections[$sectionName] = @{}
        continue
    }

    $props = Get-ItemProperty -Path $regPath -ErrorAction SilentlyContinue
    $values = @{}
    $count = 0

    foreach ($prop in $props.PSObject.Properties) {
        # Skip PowerShell metadata properties
        if ($prop.Name -match '^PS') { continue }

        $val = $prop.Value
        if ($val -is [byte[]]) {
            # Store binary as base64
            $values[$prop.Name] = @{
                type  = 'binary'
                value = [Convert]::ToBase64String($val)
            }
        }
        elseif ($val -is [int] -or $val -is [long]) {
            $values[$prop.Name] = @{
                type  = 'dword'
                value = [int]$val
            }
        }
        elseif ($val -is [string]) {
            $values[$prop.Name] = @{
                type  = 'string'
                value = $val
            }
        }
        else {
            $values[$prop.Name] = @{
                type  = 'other'
                value = "$val"
            }
        }

        $count++
        Write-Verbose "  $($prop.Name) = $val"
    }

    $export.sections[$sectionName] = $values
    Write-Host "  Exported $count values."
}

# Write JSON
$json = $export | ConvertTo-Json -Depth 5
[System.IO.File]::WriteAllText($Path, $json, [System.Text.UTF8Encoding]::new($false))

Write-Host ''
Write-Host "Saved to: $Path" -ForegroundColor Green
Write-Host "Size: $([math]::Round((Get-Item $Path).Length / 1KB, 1)) KB"
Write-Host ''
