#Requires -RunAsAdministrator
# Installs/updates the OpenMagic mouse and keyboard drivers and restarts the
# Bluetooth devices so the new driver loads without a reboot.

$root = Split-Path -Parent $PSScriptRoot

Write-Host "Installing drivers..." -ForegroundColor Cyan
pnputil /add-driver "$root\driver\mouse\magicmouse.inf" /install
pnputil /add-driver "$root\driver\keyboard\magickeyboard.inf" /install

# Device entries left over from the first install, stuck as "failed install"
Get-PnpDevice -ErrorAction SilentlyContinue |
    Where-Object { $_.InstanceId -like "*-1-OPENMAGIC" } |
    ForEach-Object {
        Write-Host "Removing stale entry $($_.InstanceId)"
        pnputil /remove-device "$($_.InstanceId)" | Out-Null
    }

# A soft restart can leave the old .sys in memory. Disabling the device tears
# its whole driver stack down, so enabling it again loads the new driver
# without a reboot. Each device is off for about a second.
Write-Host "Reloading Magic devices (each goes offline for a second)..." -ForegroundColor Cyan
Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
    Where-Object { $_.FriendlyName -like "Magic * - Bluetooth" } |
    ForEach-Object {
        Write-Host "  $($_.FriendlyName)"
        Disable-PnpDevice -InstanceId $_.InstanceId -Confirm:$false -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 800
        Enable-PnpDevice -InstanceId $_.InstanceId -Confirm:$false -ErrorAction SilentlyContinue
    }

Start-Sleep -Seconds 3
Write-Host ""
Write-Host "Status:" -ForegroundColor Cyan
Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
    Where-Object { $_.FriendlyName -like "Magic*" } |
    Format-Table Status, FriendlyName -AutoSize
