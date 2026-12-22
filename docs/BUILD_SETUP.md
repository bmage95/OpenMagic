# OpenMagic Build Setup Guide

## Overview

OpenMagic has two types of code requiring different toolchains:

| Component | Toolchain | Admin Required |
|-----------|-----------|----------------|
| Kernel drivers (`.sys`) | EWDK or VS2022/2026 + WDK | Yes (to install) |
| Service + Apps (`.exe`) | Any MSVC or VS Build Tools | Yes (to install) |

## Option A: Enterprise WDK (EWDK) — Recommended

The EWDK is a standalone ISO containing everything needed: VS Build Tools,
Windows SDK, WDK headers/libs, and compilers. No installation — just mount and use.

### Download

**EWDK for Windows 11 25H2 (Build 26100)** — 18.6 GB ISO
- VS Build Tools 17.14, WDK 10.0.26100.6584, KMDF 1.15+

1. Open: https://learn.microsoft.com/en-us/legal/windows/hardware/enterprise-wdk-license-2022
2. Accept the license agreement
3. Click the **Windows 11 25H2 EWDK with Visual Studio Build Tools** download link
4. Or direct: https://go.microsoft.com/fwlink/?linkid=2335681

**Alternative: Latest EWDK (Build 28000)** — 18.2 GB ISO
- VS Build Tools 18.8, WDK 28000.3231

1. Open: https://learn.microsoft.com/en-us/legal/windows/hardware/enterprise-wdk-license-2026
2. Accept the license, download link: https://go.microsoft.com/fwlink/?LinkId=2388321

### Setup

```powershell
# 1. Mount the ISO (right-click > Mount, or:)
Mount-DiskImage -ImagePath "C:\path\to\EWDK.iso"

# 2. Find the drive letter
$drive = (Get-DiskImage "C:\path\to\EWDK.iso" | Get-Volume).DriveLetter

# 3. Launch the build environment
& "${drive}:\LaunchBuildEnv.cmd"

# 4. Set up VS environment (inside the EWDK shell)
SetupVSEnv

# 5. Navigate to OpenMagic and build
cd C:\path\to\OpenMagic
build.bat
```

### Quick Test (after mount)

```cmd
E:\LaunchBuildEnv.cmd
SetupVSEnv
cd C:\path\to\OpenMagic
build.bat
```

## Option B: Visual Studio Build Tools + WDK (via winget)

Requires an elevated (admin) PowerShell/CMD prompt.

```powershell
# 1. Open elevated PowerShell (right-click > Run as Administrator)

# 2. Install VS Build Tools 2026 with C++ workload
winget install Microsoft.VisualStudio.BuildTools --override "--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100" --accept-source-agreements --accept-package-agreements

# 3. Install WDK (must match Windows SDK version)
winget install Microsoft.WindowsWDK.10.0.26100 --accept-source-agreements --accept-package-agreements

# 4. Open Developer Command Prompt for VS 2026, then:
cd C:\path\to\OpenMagic
build.bat
```

### Finding the Developer Command Prompt

After installing VS Build Tools:
```
"C:\Program Files\Microsoft Visual Studio\2026\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64
```

Or for VS 2022:
```
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64
```

## Driver Testing

After building the `.sys` files:

```powershell
# 1. Enable test signing (admin, reboot required)
bcdedit /set testsigning on

# 2. Reboot
shutdown /r /t 0

# 3. After reboot, install the driver
pnputil /add-driver C:\path\to\OpenMagic\build\Debug\driver\OpenMagicMouse.inf /install

# 4. Verify in Device Manager
# Look under "Human Interface Devices" for "OpenMagic Mouse" entries

# 5. To uninstall
pnputil /delete-driver oem<N>.inf /uninstall
```

### Test Signing a Driver

If using EWDK, self-sign for testing:
```cmd
# Create a test certificate
makecert -r -pe -ss PrivateCertStore -n "CN=OpenMagic Test" OpenMagicTest.cer

# Sign the driver
signtool sign /s PrivateCertStore /n "OpenMagic Test" /t http://timestamp.digicert.com build\Debug\driver\OpenMagicMouse.sys
signtool sign /s PrivateCertStore /n "OpenMagic Test" /t http://timestamp.digicert.com build\Debug\driver\OpenMagicKeyboard.sys
```

## Project Structure

```
OpenMagic/
├── driver/
│   ├── common/apple_hid.h          # Shared Apple HID definitions
│   ├── mouse/
│   │   ├── magicmouse.c            # KMDF lower filter driver
│   │   ├── magicmouse.h            # Driver header
│   │   └── magicmouse.inf          # Driver INF (PnP installation)
│   └── keyboard/
│       ├── magickeyboard.c          # KMDF lower filter driver
│       ├── magickeyboard.h          # Driver header
│       └── magickeyboard.inf        # Driver INF
├── service/
│   ├── service.c                    # Windows service (named-pipe IPC)
│   └── service.h
├── app/
│   └── mouse/
│       ├── gesture_engine.c         # Touch → gesture → input injection
│       └── gesture_engine.h
├── build.bat                        # Build script
└── docs/
    └── BUILD_SETUP.md               # This file
```

## Supported Hardware

| Device | BT Hardware ID | USB Hardware ID |
|--------|---------------|-----------------|
| Magic Mouse 2009 | `BTHENUM\..._PID&030d` | — |
| Magic Mouse 2015 | `BTHENUM\..._PID&0269` | `USB\Vid_05ac&Pid_0269&MI_01` |
| Magic Mouse 2024 | `BTHENUM\..._PID&0323` | `USB\Vid_05ac&Pid_0323&MI_01` |
| Magic Keyboard 2015 | `BTHENUM\..._PID&0267` | `USB\Vid_05ac&Pid_0267&MI_01` |
| Magic Keyboard w/ Numpad 2017 | `BTHENUM\..._PID&026c` | `USB\Vid_05ac&Pid_026c&MI_01` |
| Magic Keyboard 2021 | `BTHENUM\..._PID&029c` | — |
| MK w/ Touch ID 2021 | `BTHENUM\..._PID&029a` | — |
| MK w/ Touch ID + Numpad 2021 | `BTHENUM\..._PID&029f` | — |
| Magic Keyboard 2024 | `BTHENUM\..._PID&0320` | — |
| MK w/ Touch ID 2024 | `BTHENUM\..._PID&0321` | — |
| MK w/ Touch ID + Numpad 2024 | `BTHENUM\..._PID&0322` | — |

## Notes

- The EWDK ISO does NOT require installation. Mount it, run `LaunchBuildEnv.cmd`.
- KMDF 1.15 is targeted for Windows 10+ compatibility.
- Drivers must be test-signed or EV-signed for Windows 10/11.
