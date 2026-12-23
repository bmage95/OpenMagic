<p align="center">
  <img src="docs/assets/logo.svg" width="128" height="128" alt="OpenMagic logo">
</p>

<h1 align="center">OpenMagic</h1>

<p align="center">
  <b>Full Apple Magic Mouse & Magic Keyboard support for Windows.</b><br>
  Multi-touch gestures, smooth scrolling, and Mac-style key remapping — open source and free.
</p>

<p align="center">
  <a href="https://github.com/bmage95/OpenMagic/releases/latest"><img src="https://img.shields.io/github/v/release/bmage95/OpenMagic?label=download&color=6D5BFF" alt="Latest release"></a>
  <a href="https://github.com/bmage95/OpenMagic/releases"><img src="https://img.shields.io/github/downloads/bmage95/OpenMagic/total?color=9B4BFF" alt="Downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--2.0-blue" alt="License: GPL-2.0"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%20%2F%2011-0078D6" alt="Windows 10/11">
  <a href="https://github.com/bmage95/OpenMagic/stargazers"><img src="https://img.shields.io/github/stars/bmage95/OpenMagic?style=flat&color=FFD36E" alt="Stars"></a>
</p>

<p align="center">
  <a href="https://github.com/bmage95/OpenMagic/releases/latest"><b>⬇ Download</b></a> ·
  <a href="#-features">Features</a> ·
  <a href="#-install">Install</a> ·
  <a href="#-driver-signing--why-you-see-a-warning">Driver signing</a> ·
  <a href="#-supported-devices">Devices</a> ·
  <a href="#-faq">FAQ</a> ·
  <a href="#-building-from-source">Build</a>
</p>

<p align="center">
  <img src="docs/assets/demo.svg" width="720" alt="OpenMagic — two-finger scroll, swipe navigation, and battery in the tray">
  <br><sub><i>Illustration of the core features. Have a Magic device? A real screen recording PR is very welcome.</i></sub>
</p>

---

## What is OpenMagic?

Apple's Magic Mouse and Magic Keyboard pair with Windows over Bluetooth, but Windows
only sees them as a basic mouse and keyboard — no multi-touch, no gestures, no smooth
scrolling, and the modifier keys sit in the wrong places for a PC.

**OpenMagic** adds the missing pieces: it reads the devices' native multi-touch and HID
data at the driver level and turns it into real Windows input — two-finger scrolling,
swipe-to-navigate, configurable pointer behaviour, battery reporting, and full Mac-style
keyboard remapping. It's a small, native Windows stack (kernel drivers + a background
service + two lightweight tray apps), with no telemetry and no account.

### How it compares

If you've used the excellent (but paid) **Magic Utilities**, OpenMagic aims to cover the
everyday essentials as a free, open alternative. Honest comparison:

| | OpenMagic | Magic Utilities |
|---|:---:|:---:|
| Price | **Free, open source (GPL-2.0)** | Paid subscription |
| Multi-touch scroll & swipe | ✅ | ✅ |
| Mac-style key remapping | ✅ | ✅ |
| Battery in the tray | ✅ | ✅ |
| No account / no telemetry | ✅ | ✅ |
| Source you can audit & build | ✅ | ❌ |
| **Officially signed drivers** (no test-signing needed) | ❌ *(see below)* | ✅ |
| Polished installer & support | Getting there | ✅ Mature |

The one real trade-off is **driver signing**: OpenMagic's drivers are test-signed, so you
must enable test-signing mode (and have Secure Boot off). A paid product can afford a
Microsoft-recognised certificate; an unfunded open-source project can't (yet). We document
this openly below — if it's a dealbreaker for you, Magic Utilities is a great product and
worth the money.

## ✨ Features

**Mouse**
- 🖱️ **Multi-touch gestures** — two-finger vertical scrolling and two-finger swipe to go back/forward
- 🌊 **Smooth, accelerated scrolling** with momentum (natural or classic direction)
- 🎯 **Pointer tuning** — speed, acceleration, and edge/palm dead zones
- 🔋 **Battery level** in the system tray, with a low-battery warning
- 🧩 Per-axis control: vertical-only, horizontal, or orthogonal lock

**Keyboard**
- ⌨️ **Mac-style modifier remapping** — map ⌘/⌥/⌃ to Ctrl/Alt/Win however you like
- 🔠 **Function & Eject keys** — F13–F15 → PrtSc / ScrLk / Pause, F16–F19 → launch apps, and the ⏏ Eject key → Print Screen (fully reassignable)
- 🌍 **ISO/ANSI layout** handling, including the ISO `§`/`±` key swap
- 🔋 Battery reporting in the tray

**System**
- 🪶 Native C / Win32 — tiny footprint, no .NET or Electron
- 🔒 100% local — no telemetry, no network, no account
- 🚀 Starts with Windows and lives quietly in a **single tray icon** (shared across both apps) that shows each device's live battery level
- 🧰 Bundled diagnostics (`omdiag` / `kbdiag`) for capturing raw HID reports when something misbehaves
- ♻️ Optional one-click **settings import** if you're coming from another Magic-device tool

## ⬇ Download

Grab the latest build from the [**Releases**](https://github.com/bmage95/OpenMagic/releases/latest) page. Three packages are available:

| Package | What's inside | For |
|---|---|---|
| **OpenMagic-Setup.exe** | Mouse + Keyboard drivers, service, and both tray apps | Most people — installs everything |
| **OpenMagicMouse.zip** | Mouse driver + Mouse tray app | Only have a Magic Mouse |
| **OpenMagicKeyboard.zip** | Keyboard driver + Keyboard tray app | Only have a Magic Keyboard |

> [!IMPORTANT]
> The **drivers are not yet signed by a trusted certificate authority**, so installing
> them requires putting Windows into test-signing mode. This is a one-time setup and is
> explained fully in [Driver signing](#-driver-signing--why-you-see-a-warning) below.
> **Please read that section before installing.**

## 📦 Install

### 1. Turn off Secure Boot (only if you have it on)

Test-signed drivers can only load when **Secure Boot is OFF**. Most desktops ship with it
off; many laptops ship with it on. If yours is on, disable it in your UEFI/BIOS first — see
the [signing section](#-driver-signing--why-you-see-a-warning) for why this is required.

### 2. Install OpenMagic

**Installer (recommended):** download `OpenMagic-Setup.exe` and run it. It trusts the test
certificate, enables test-signing mode, installs the drivers, registers the background
service, and sets the tray apps to start with Windows. **Reboot once afterward** so
test-signing takes effect. You'll see a small "Test Mode" watermark on the desktop — expected.

**Portable / manual:** unzip the package and, from an **Administrator** prompt:

```powershell
# One time: trust the public test certificate + enable test-signing, then REBOOT
certutil -addstore -f Root OpenMagicTest.cer
certutil -addstore -f TrustedPublisher OpenMagicTest.cer
bcdedit /set testsigning on

# After the reboot: install the driver(s)
pnputil /add-driver OpenMagicMouse.inf /install
pnputil /add-driver OpenMagicKeyboard.inf /install

# Then launch the tray app(s) — they'll start with Windows from now on
OpenMagicMouse.exe
OpenMagicKeyboard.exe
```

Pair your Magic Mouse / Keyboard over Bluetooth as normal (Settings → Bluetooth & devices),
and OpenMagic takes over automatically.

### Uninstall

Use the installer's uninstaller, or manually:

```powershell
pnputil /delete-driver oem<N>.inf /uninstall   # for each OpenMagic driver
bcdedit /set testsigning off                     # optional: leave test mode
```

## 🔐 Driver signing & why you see a warning

**The honest version.** OpenMagic includes two **kernel-mode drivers**. Windows will only
load a kernel driver automatically if it is signed with a Microsoft-recognised certificate.
There is no free way around that requirement — here's exactly how it stands:

| Signing path | Cost | What users experience | Status |
|---|---|---|---|
| **Test-signing mode** | Free | Enable test mode once + reboot (Secure Boot off) | ✅ What we ship today |
| **EV certificate + Microsoft attestation** | ~$200–500/yr for the certificate | Installs cleanly, no warnings | ⏳ Needs project funding |
| **WHQL certification** | EV cert + lab testing | Installs cleanly, Windows Update eligible | 🎯 Long-term goal |

- Microsoft requires an **Extended Validation (EV) code-signing certificate even to use their
  *free* attestation signing service** — the EV certificate is the gatekeeper, not the signing
  itself. ([Microsoft: driver signing offerings](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings))
- EV certificates for drivers run roughly **$200–500/year** and require a verified legal
  identity. Azure Trusted Signing is **not** currently accepted as a substitute for kernel
  drivers. ([Microsoft Q&A](https://learn.microsoft.com/en-us/answers/questions/5866910/hardware-program-verification-using-azures-trusted))
- Free services like the **SignPath Foundation** can sign the user-mode `.exe` apps, but **not**
  the kernel `.sys` drivers.
- Test-signing mode is officially a development setting. It slightly lowers one security boundary
  (it lets *any* test-signed driver load), which is why we document it honestly rather than
  burying it. If that trade-off isn't acceptable for your machine, wait for signed releases.

**Want signed drivers for everyone?** That's the one thing money actually solves here. If this
project gets funding for an EV certificate, drivers will install with no warnings and no test
mode. See [Supporting the project](#-supporting-the-project).

## 🖐️ Gestures

| Gesture | Action |
|---|---|
| One finger | Move pointer |
| Two fingers up / down | Scroll (smooth, with momentum) |
| Two fingers swipe left / right | Back / forward |
| Click | Primary click (ends any active scroll) |

All thresholds, speed, acceleration, scroll direction, and swipe behaviour are configurable
in the Mouse tray app.

## ⌨️ Keyboard remapping

Defaults are tuned so a Magic Keyboard feels natural on Windows:

| Mac key | Default on Windows | Configurable |
|---|---|---|
| ⌘ Command (left) | Ctrl (left) | ✅ |
| ⌘ Command (right) | Win | ✅ |
| ⌃ Control (left) | Win | ✅ |
| ⌥ Option | Alt | ✅ |
| F13 / F14 / F15 | PrtSc / ScrLk / Pause | ✅ |
| F16–F19 | Launch apps (Explorer, Calc, …) | ✅ |
| ⏏ Eject | Print Screen | ✅ (Delete, Insert, Scroll Lock, Pause, pass-through, or off) |

## 💻 Supported devices

### Magic Mouse
- [x] Magic Mouse (2009) — `PID 030D / 0310`
- [x] Magic Mouse 2 (2015) — `PID 0269`
- [x] Magic Mouse (USB-C, 2024) — `PID 0323`

### Magic Keyboard
- [x] Magic Keyboard (2015) — `PID 0267`
- [x] Magic Keyboard with Numpad (2017) — `PID 026C`
- [x] Magic Keyboard (2021) — `PID 029C`
- [x] Magic Keyboard with Touch ID (2021) — `PID 029A`
- [x] Magic Keyboard with Touch ID + Numpad (2021) — `PID 029F`
- [x] Magic Keyboard (USB-C, 2024) — `PID 0320`
- [x] Magic Keyboard with Touch ID (2024) — `PID 0321`
- [x] Magic Keyboard with Touch ID + Numpad (2024) — `PID 0322`

> Touch ID itself is not usable for authentication on Windows (Apple provides no Windows driver
> for the Secure Enclave) — the keyboards otherwise work fully.

## ♻️ Importing existing settings

If you've used another Magic-device utility, OpenMagic can import your preferences so you don't
start from scratch. Run the importer (or use **Import settings** in the app):

```powershell
tools\import_settings.ps1
```

This only reads settings already present on your own machine; nothing leaves your PC.

## 🛠️ Building from source

OpenMagic builds with the **Enterprise WDK (EWDK)** — a single mountable ISO, no installation.

```powershell
# 1. Mount the EWDK ISO and launch its build environment
D:\LaunchBuildEnv.cmd

# 2. From the OpenMagic folder
build.bat            # build everything
build.bat app        # apps only
build.bat driver     # drivers only
build.bat clean      # clean
```

Full toolchain details, driver test-signing, and the device hardware IDs are in
[docs/BUILD_SETUP.md](docs/BUILD_SETUP.md).

## ❓ FAQ

**Why does it need kernel drivers?**
Multi-touch and the raw HID reports Apple's devices send aren't exposed to normal Windows apps.
Reading them reliably means sitting in the driver stack, below the Bluetooth HID class driver.

**Is it safe? What's the "Test Mode" watermark?**
The code is fully open — read it. Test Mode is a Windows setting that lets unsigned-by-a-CA
drivers load; it's the only free way to run a community kernel driver. See
[Driver signing](#-driver-signing--why-you-see-a-warning).

**Does it phone home?**
No. No telemetry, no network calls, no account. Everything is local.

**My mouse scrolls the wrong way / too fast.**
Open the Mouse tray app → scrolling settings. Direction, speed, acceleration, and smoothness
are all adjustable.

**Will this work over USB?**
Bluetooth is the primary, tested path. USB hardware IDs are included in the INFs but are less
tested — reports welcome.

**Can you make the install not require test mode?**
Only an EV-signed driver does that, and the certificate costs money. See
[Supporting the project](#-supporting-the-project).

## 🗺️ Roadmap

- [ ] EV-signed driver releases (no test mode) — **needs funding**
- [ ] WHQL certification / Windows Update distribution
- [ ] Per-application gesture profiles
- [ ] winget package
- [ ] Localisation

## 🤝 Contributing

Contributions are very welcome — bug reports, device testing, and PRs. Please read
[CONTRIBUTING.md](CONTRIBUTING.md) first. Good first areas: USB-path testing, additional device
confirmations, and gesture tuning.

## 💜 Supporting the project

The single biggest thing funding unlocks is an **EV code-signing certificate**, which makes the
drivers install cleanly for everyone with no test mode. If you'd like to help with that, open an
issue or watch the Releases page for a funding link once the project is set up.

## 🙏 Credits & acknowledgements

- Apple's multi-touch HID report format was cross-referenced against the open-source Linux
  kernel [`hid-magicmouse`](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-magicmouse.c)
  driver (GPL-2.0).
- Bluetooth L2CAP / BRB interception follows Microsoft's public
  [Bluetooth driver documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/bluetooth/).
- Built with the Windows Driver Framework (KMDF) and the Win32 API.

## 📄 License

[GPL-2.0](LICENSE) © 2026 The OpenMagic contributors.

## ⚠️ Disclaimer

OpenMagic is an independent, community project. It is **not affiliated with, endorsed by, or
sponsored by Apple Inc.** or any other company. "Apple", "Magic Mouse", and "Magic Keyboard" are
trademarks of Apple Inc., used here only to describe hardware compatibility. The software is
provided "as is", without warranty of any kind. Kernel drivers interact with your system at a
low level — install at your own risk and read the source.
