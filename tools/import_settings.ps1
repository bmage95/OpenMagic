<#
.SYNOPSIS
    Import settings from Magic Utilities into OpenMagic.

.DESCRIPTION
    Reads mouse, keyboard, and engine tuning settings from the existing
    Magic Utilities registry keys (HKCU\SOFTWARE\MagicUtilities) and
    writes them to the OpenMagic registry keys (HKCU\SOFTWARE\OpenMagic).

.PARAMETER WhatIf
    Show what would be imported without writing anything.

.PARAMETER Verbose
    Print each key/value as it is processed.

.EXAMPLE
    .\import_settings.ps1 -WhatIf
    .\import_settings.ps1 -Confirm
#>
[CmdletBinding(SupportsShouldProcess, ConfirmImpact = 'High')]
param()

$ErrorActionPreference = 'Stop'

# ── Source and destination registry paths ──────────────────────────────

$SrcMouseUser    = 'HKCU:\SOFTWARE\MagicUtilities\MagicMouse'
$SrcMouseEngine  = 'HKCU:\SOFTWARE\MagicUtilities\MagicMouse'
$SrcKeyboard     = 'HKCU:\SOFTWARE\MagicUtilities\MagicKeyboard'

$DstMouseUser    = 'HKCU:\SOFTWARE\OpenMagic\MagicMouse\UserSettings'
$DstMouseEngine  = 'HKCU:\SOFTWARE\OpenMagic\MagicMouse\EngineSettings'
$DstKeyboard     = 'HKCU:\SOFTWARE\OpenMagic\MagicKeyboard'

# ── Mapping tables ────────────────────────────────────────────────────

# Each entry: @{ Src = source value name; Dst = dest value name (optional, defaults to Src) }
$MouseUserKeys = @(
    @{ Src = 'usScrolling' }
    @{ Src = 'usScrollingSmooth' }
    @{ Src = 'usScrollingInverseVerti' }
    @{ Src = 'usScrollingInverseHori' }
    @{ Src = 'usScrollOrthogonalOnly' }
    @{ Src = 'usScrollingNoHorizontal' }
    @{ Src = 'usScrollAccelerated' }
    @{ Src = 'usScrollSpeed' }
    @{ Src = 'usSwipeNavigateLeft' }
    @{ Src = 'usSwipeNavigateRight' }
    @{ Src = 'usSwapNavigate' }
    @{ Src = 'm1TapToClick' }
    @{ Src = 'usBasePointerSpeed' }
    @{ Src = 'dsLeftHanded' }
    @{ Src = 'dsLeftRightButtonSplit' }
    @{ Src = 'usSwipeUp' }
    @{ Src = 'usSwipeDown' }
    @{ Src = 'usDoubleTapDrag' }
    @{ Src = 'usMiddleClick' }
    @{ Src = 'usMiddleClickKind' }
)

$MouseEngineKeys = @(
    @{ Src = 'esSwipeHoriOffset' }
    @{ Src = 'esSwipeVertiOffset' }
    @{ Src = 'esScrollStepFactor' }
    @{ Src = 'esScrollHoriOffset' }
    @{ Src = 'esScrollVertiOffset' }
    @{ Src = 'esTapDelay' }
    @{ Src = 'esTapOffsetAllowed' }
    @{ Src = 'esTapSense' }
    @{ Src = 'esDoubleTapDragMinDelay' }
    @{ Src = 'esDoubleTapDragMaxDelay' }
    @{ Src = 'esBlockTimeAfterReset' }
    @{ Src = 'esSwipeNaviBlockTime' }
    @{ Src = 'esIgnoreSideTouchesLeft' }
    @{ Src = 'esIgnoreSideTouchesRight' }
    @{ Src = 'esIgnoreBottomTouches' }
    @{ Src = 'esTapToClickFromTop' }
    @{ Src = 'esMiddleClick1Start' }
    @{ Src = 'esMiddleClick1End' }
    @{ Src = 'esStopScrollMoveOffset' }
)

$KeyboardKeys = @(
    @{ Src = 'mkShiftLeft' }
    @{ Src = 'mkShiftRight' }
    @{ Src = 'mkControlLeft' }
    @{ Src = 'mkControlRight' }
    @{ Src = 'mkOptionLeft' }
    @{ Src = 'mkOptionRight' }
    @{ Src = 'mkCommandLeft' }
    @{ Src = 'mkCommandRight' }
    @{ Src = 'mkFn' }
    @{ Src = 'mkCapsLock' }
    @{ Src = 'DirectFKeys' }
    @{ Src = 'IsoSwapKeys' }
    @{ Src = 'SleepShortcut' }
    @{ Src = 'EjectMapping' }
    @{ Src = 'f13PrintScreen' }
    @{ Src = 'f14ScrollLock' }
    @{ Src = 'f15PauseBreak' }
    @{ Src = 'f16InApp' }
    @{ Src = 'f16AppPath' }
    @{ Src = 'f17InApp' }
    @{ Src = 'f17AppPath' }
    @{ Src = 'f18InApp' }
    @{ Src = 'f18AppPath' }
    @{ Src = 'f19InApp' }
    @{ Src = 'f19AppPath' }
    @{ Src = 'KeyboardLayout' }
    @{ Src = 'FnEmojis' }
    @{ Src = 'FnNumpadEnter' }
)

# ── Helpers ───────────────────────────────────────────────────────────

function Ensure-Key {
    param([string]$Path)
    if (-not (Test-Path $Path)) {
        if ($PSCmdlet.ShouldProcess($Path, 'Create registry key')) {
            New-Item -Path $Path -Force | Out-Null
            Write-Verbose "  Created key: $Path"
        }
    }
}

function Copy-Values {
    param(
        [string]$SrcPath,
        [string]$DstPath,
        [array]$KeyMap,
        [string]$SectionName
    )

    if (-not (Test-Path $SrcPath)) {
        Write-Warning "Source key not found: $SrcPath — skipping $SectionName"
        return @{ Found = 0; Copied = 0; Missing = 0 }
    }

    $srcValues = Get-ItemProperty -Path $SrcPath -ErrorAction SilentlyContinue
    $found = 0; $copied = 0; $missing = 0

    foreach ($entry in $KeyMap) {
        $srcName = $entry.Src
        $dstName = if ($entry.Dst) { $entry.Dst } else { $srcName }

        $val = $srcValues.$srcName
        if ($null -eq $val) {
            $missing++
            Write-Verbose "  SKIP $srcName (not present in source)"
            continue
        }

        $found++
        $displayVal = $val
        if ($val -is [byte[]]) { $displayVal = ($val | ForEach-Object { '{0:X2}' -f $_ }) -join ' ' }

        if ($WhatIfPreference) {
            Write-Host "  [WhatIf] $srcName = $displayVal  ->  $DstPath\$dstName"
        }
        else {
            if ($PSCmdlet.ShouldProcess("$DstPath\$dstName = $displayVal", 'Set registry value')) {
                Ensure-Key -Path $DstPath
                if ($val -is [int] -or $val -is [long]) {
                    Set-ItemProperty -Path $DstPath -Name $dstName -Value ([int]$val) -Type DWord
                }
                elseif ($val -is [string]) {
                    Set-ItemProperty -Path $DstPath -Name $dstName -Value $val -Type String
                }
                elseif ($val -is [byte[]]) {
                    Set-ItemProperty -Path $DstPath -Name $dstName -Value $val -Type Binary
                }
                else {
                    Set-ItemProperty -Path $DstPath -Name $dstName -Value $val
                }
                $copied++
                Write-Verbose "  SET  $dstName = $displayVal"
            }
        }
    }

    return @{ Found = $found; Copied = $copied; Missing = $missing }
}

# ── Main ──────────────────────────────────────────────────────────────

Write-Host ''
Write-Host '╔══════════════════════════════════════════════════════╗'
Write-Host '║   OpenMagic — Import Settings from Magic Utilities  ║'
Write-Host '╚══════════════════════════════════════════════════════╝'
Write-Host ''

if ($WhatIfPreference) {
    Write-Host '  Mode: DRY RUN (no changes will be made)' -ForegroundColor Yellow
    Write-Host ''
}

$totalFound = 0; $totalCopied = 0; $totalMissing = 0

# ── Mouse user settings ──
Write-Host '── Mouse User Settings ──' -ForegroundColor Cyan
$r = Copy-Values -SrcPath $SrcMouseUser -DstPath $DstMouseUser -KeyMap $MouseUserKeys -SectionName 'Mouse User Settings'
$totalFound += $r.Found; $totalCopied += $r.Copied; $totalMissing += $r.Missing
Write-Host "   Found: $($r.Found)  Copied: $($r.Copied)  Missing: $($r.Missing)"
Write-Host ''

# ── Mouse engine tuning ──
Write-Host '── Mouse Engine Tuning ──' -ForegroundColor Cyan
$r = Copy-Values -SrcPath $SrcMouseEngine -DstPath $DstMouseEngine -KeyMap $MouseEngineKeys -SectionName 'Mouse Engine Tuning'
$totalFound += $r.Found; $totalCopied += $r.Copied; $totalMissing += $r.Missing
Write-Host "   Found: $($r.Found)  Copied: $($r.Copied)  Missing: $($r.Missing)"
Write-Host ''

# ── Keyboard settings ──
Write-Host '── Keyboard Settings ──' -ForegroundColor Cyan
$r = Copy-Values -SrcPath $SrcKeyboard -DstPath $DstKeyboard -KeyMap $KeyboardKeys -SectionName 'Keyboard Settings'
$totalFound += $r.Found; $totalCopied += $r.Copied; $totalMissing += $r.Missing
Write-Host "   Found: $($r.Found)  Copied: $($r.Copied)  Missing: $($r.Missing)"
Write-Host ''

# ── Summary ──
Write-Host '════════════════════════════════════════════════════════' -ForegroundColor Green
Write-Host "  Total values found:   $totalFound"
Write-Host "  Total values copied:  $totalCopied"
Write-Host "  Total values missing: $totalMissing"
if ($WhatIfPreference) {
    Write-Host '  (Dry run — nothing was written)' -ForegroundColor Yellow
}
Write-Host '════════════════════════════════════════════════════════' -ForegroundColor Green
Write-Host ''
