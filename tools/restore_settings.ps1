<#
.SYNOPSIS
    Restore OpenMagic settings from a JSON backup.

.DESCRIPTION
    Reads a JSON file created by export_settings.ps1 and writes the
    values back into the OpenMagic registry keys.

.PARAMETER Path
    Path to the JSON backup file.

.PARAMETER WhatIf
    Show what would be restored without writing.

.PARAMETER Verbose
    Show detailed output.

.EXAMPLE
    .\restore_settings.ps1 -Path .\OpenMagic_settings_20261217.json -WhatIf
    .\restore_settings.ps1 -Path .\OpenMagic_settings_20261217.json -Confirm
#>
[CmdletBinding(SupportsShouldProcess, ConfirmImpact = 'High')]
param(
    [Parameter(Mandatory)]
    [ValidateScript({ Test-Path $_ })]
    [string]$Path
)

$ErrorActionPreference = 'Stop'

Write-Host ''
Write-Host '╔══════════════════════════════════════════════════════╗'
Write-Host '║   OpenMagic — Restore Settings from Backup          ║'
Write-Host '╚══════════════════════════════════════════════════════╝'
Write-Host ''

$json = [System.IO.File]::ReadAllText((Resolve-Path $Path).Path)
$backup = $json | ConvertFrom-Json

Write-Host "  Backup file:    $Path"
Write-Host "  Export date:    $($backup.exportDate)"
Write-Host "  Export version: $($backup.exportVersion)"
Write-Host ''

$regPaths = @{
    'MouseUserSettings'    = 'HKCU:\SOFTWARE\OpenMagic\MagicMouse\UserSettings'
    'MouseEngineSettings'  = 'HKCU:\SOFTWARE\OpenMagic\MagicMouse\EngineSettings'
    'KeyboardSettings'     = 'HKCU:\SOFTWARE\OpenMagic\MagicKeyboard'
}

$totalRestored = 0
$totalSkipped  = 0

foreach ($section in $backup.sections.PSObject.Properties) {
    $sectionName = $section.Name
    $values      = $section.Value

    if (-not $regPaths.ContainsKey($sectionName)) {
        Write-Warning "Unknown section '$sectionName' — skipping"
        continue
    }

    $regPath = $regPaths[$sectionName]
    Write-Host "── $sectionName ──" -ForegroundColor Cyan

    $restored = 0

    foreach ($prop in $values.PSObject.Properties) {
        $name    = $prop.Name
        $entry   = $prop.Value
        $valType = $entry.type
        $rawVal  = $entry.value

        $regType = 'DWord'
        $val     = $rawVal

        switch ($valType) {
            'dword' {
                $val = [int]$rawVal
                $regType = 'DWord'
            }
            'string' {
                $val = [string]$rawVal
                $regType = 'String'
            }
            'binary' {
                $val = [Convert]::FromBase64String($rawVal)
                $regType = 'Binary'
            }
            default {
                $val = [string]$rawVal
                $regType = 'String'
            }
        }

        $display = $val
        if ($val -is [byte[]]) { $display = ($val | ForEach-Object { '{0:X2}' -f $_ }) -join ' ' }

        if ($WhatIfPreference) {
            Write-Host "  [WhatIf] $name = $display ($regType)"
            $restored++
        }
        elseif ($PSCmdlet.ShouldProcess("$regPath\$name = $display", 'Set registry value')) {
            if (-not (Test-Path $regPath)) {
                New-Item -Path $regPath -Force | Out-Null
                Write-Verbose "  Created key: $regPath"
            }
            Set-ItemProperty -Path $regPath -Name $name -Value $val -Type $regType
            Write-Verbose "  SET $name = $display"
            $restored++
        }
        else {
            $totalSkipped++
        }
    }

    Write-Host "  Restored: $restored values"
    $totalRestored += $restored
}

Write-Host ''
Write-Host '════════════════════════════════════════════════════════' -ForegroundColor Green
Write-Host "  Total restored: $totalRestored"
Write-Host "  Total skipped:  $totalSkipped"
if ($WhatIfPreference) {
    Write-Host '  (Dry run — nothing was written)' -ForegroundColor Yellow
}
Write-Host '════════════════════════════════════════════════════════' -ForegroundColor Green
Write-Host ''
