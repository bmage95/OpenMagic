# OpenMagic — project brief for Claude (and contributors)

This file is read automatically by [Claude Code](https://claude.com/claude-code) when you
open the repo, and it's a good orientation for any human too. It's the *how this project
works and how to change it safely* guide; `CONTRIBUTING.md` covers the PR process.

OpenMagic is an open-source driver + utility suite for **Apple Magic Mouse and Magic
Keyboard on Windows** — multi-touch gestures, Mac-style key remapping, battery in the tray.
Native C / Win32 + KMDF. No .NET, no Electron, no telemetry, no network, no account.

---

## Repo layout

```
driver/
  common/      shared headers (HID report structs, BT filter defs, wire protocol)
  mouse/       OpenMagicMouse.sys  — KMDF lower-filter + raw PDO   (.c .h .inf .rc)
  keyboard/    OpenMagicKeyboard.sys — KMDF lower-filter + raw PDO (.c .h .inf .rc)
service/       OpenMagicService.exe — bridges drivers <-> apps over named pipes
app/
  common/      tray icon, device monitor (battery/presence), about box
  mouse/        OpenMagicMouse.exe — tray + settings UI + gesture engine
  keyboard/     OpenMagicKeyboard.exe — tray + settings UI
tools/         omdiag/kbdiag (HID capture), settings import/export, install_drivers.ps1
installer/     OpenMagic.nsi (NSIS) + public test certificate
docs/          build setup, brand assets
build/         local build output + direct-cl helper scripts (gitignored)
```

---

## Architecture (the important part)

- Each driver is a **KMDF 1.15 lower-filter** that attaches **below `HidBth.sys`** on the
  Bluetooth HID device (`BTHENUM`). It intercepts `IOCTL_INTERNAL_BTH_SUBMIT_BRB`
  (L2CAP ACL transfers) and **edits the HID input report in place before HidBth parses
  it**. That's how remapping/gesture data is injected without a custom HID stack.
- Each driver also exposes a **raw PDO** with a device-interface GUID so user mode can pull
  touch frames, battery, and diagnostics via `DeviceIoControl`. User-mode code finds it
  with `SetupDiGetClassDevs` on that GUID (see `app/common/device_monitor.c`).
- The **gesture engine** lives in user mode (`app/mouse/gesture_engine.c`): it reads touch
  frames from the mouse PDO and synthesizes scroll / swipe / click via `SendInput`.
- The **service** relays settings changes from the apps to the drivers over named pipes
  (`PIPE_MOUSE` / `PIPE_KEYBOARD`); settings also persist in `HKCU\Software\OpenMagic`.

### HID report facts worth knowing (don't guess these — they were captured from hardware)
- **Mouse multi-touch** is report `0x12`; touch parsing follows Linux `hid-magicmouse`.
  Over Bluetooth the report is larger than HidBth's default read, so the filter swaps in a
  bigger buffer or reports arrive split.
- **Keyboard** input report `0x01` is 10 bytes: `[id][mods][vendor][6 keys][consumer/fn]`.
  The **Eject (⏏) key is byte index 9, bit `0x01`** (down=`01`, up=`00`) — *not* in the
  6-key array. The driver consumes that bit and injects a configurable HID usage
  (default Print Screen `0x46`); see `ejectKeyUsage` / the `KB_WIRE` struct.

---

## Build

The toolchain is the **EWDK** (Enterprise WDK ISO — self-contained, no Visual Studio
install needed). Mount the ISO; these notes assume it mounts at `D:\`.

- **Drivers**: built + test-signed, catalog generated with `Inf2Cat`, catalog signed. The
  test certificate is `CN=OpenMagic Test` (the repo ships only its **public** half,
  `installer/OpenMagicTest.cer`; the private key never leaves the maintainer's machine).
- **Apps / service**: plain Win32, link against the WDK/SDK UM libs.

### ⚠️ Build gotchas (these will waste your time if you don't know them)
1. **`build.bat` / the EWDK `SetupBuildEnv.cmd` cannot run non-interactively** — they spawn
   an interactive sub-shell that swallows the rest of the script. For automated/agent
   builds use **direct `cl` invocations** that set `PATH` to the VC `Hostx64\x64` and WDK
   bin dirs and pass `/I` includes + `/LIBPATH` explicitly (no `SetupBuildEnv`). See the
   helper scripts in `build/` (gitignored) for the exact pattern.
2. **Helper `.cmd` files must have CRLF line endings**, or `cmd.exe` misparses them.
3. **Stop the running `.exe` before relinking it** (e.g. `taskkill /IM OpenMagicMouse.exe`)
   — a live process holds a file lock and the link fails with LNK1104.
4. From Git Bash, `cmd /c ...` mangles `/c` into `C:/`. Run Windows build commands through
   PowerShell as `cmd.exe /c "..."` instead.

---

## Install / iterate without rebooting

The user of this project is (understandably) allergic to reboots. Minimize them:

- To load a rebuilt driver, **disable then re-enable the device** (or use
  `tools/install_drivers.ps1`, which does this) — ~10 s, **no reboot**.
- Windows won't replace an already-staged driver package unless the INF **`DriverVer` is
  bumped**. Bump it (date + version) and regenerate/re-sign the catalog on every driver
  change you want to actually take effect.
- Test-signed kernel drivers require **test-signing mode ON** and **Secure Boot OFF**.
  There is **no free way to CA-trust a kernel driver** — the EV certificate (~$200–500/yr)
  is the gatekeeper even for Microsoft's free attestation signing. This is documented
  honestly in the README and `SECURITY.md`; don't claim otherwise.

---

## Conventions / guardrails

- **Keep it local.** No telemetry, no network calls, no account. Don't add any.
- **Never commit** built binaries (`*.sys/.cat/.exe`), logs (may contain Bluetooth MACs),
  certificates with private keys, or personal paths/identifiers. `.gitignore` enforces most
  of this — check `git diff --cached` before committing.
- **Author identity**: this repo's git user is set per-repo to the project account's GitHub
  noreply address; keep real personal emails out of public history.
- **License is GPL-2.0** (the touch parsing references the GPL-2.0 Linux `hid-magicmouse`).
- Diagnostics: `tools/omdiag` (mouse) and `tools/kbdiag` (keyboard) dump raw HID reports;
  `--watch` logs to `logs/`. Reach for these before guessing at a report format.

## Making a change, end to end
1. Edit the source.
2. Build the affected piece (direct-`cl` helper for drivers/apps; see gotchas above).
3. If a driver changed: bump `DriverVer`, re-sign the catalog, reload via device
   disable/enable.
4. Test on real hardware (there's no substitute — capture with omdiag/kbdiag if unsure).
5. `tools/package_release.ps1` builds the zips + the NSIS installer into `dist/`.
