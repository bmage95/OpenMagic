# Contributing to OpenMagic

Thanks for your interest! OpenMagic is a community project and contributions of all
sizes are welcome — bug reports, device confirmations, documentation, and code.

## Ways to help

- **Report a device** — tell us your exact Magic Mouse/Keyboard model, PID, and whether
  everything works. Even "works fine" reports are useful.
- **File bugs** — include your Windows version, the device, and `logs\mouse_diag.log` if
  relevant. **Scrub your Bluetooth MAC address** from any log before posting it.
- **Test the USB path** — most testing so far is over Bluetooth.
- **Improve gesture tuning** — thresholds, acceleration curves, swipe sensitivity.

## Development setup

New here? Read [CLAUDE.md](CLAUDE.md) first — it's the project brief (architecture, the
BRB-filter design, HID report facts, and the build/signing/reload gotchas). It's written so
[Claude Code](https://claude.com/claude-code) picks it up automatically if you develop with
AI assistance, but it's the fastest orientation for humans too.

See [docs/BUILD_SETUP.md](docs/BUILD_SETUP.md) for the toolchain. In short: mount the
Enterprise WDK ISO, launch its build environment, and run `build.bat`.

```powershell
build.bat          # everything
build.bat app      # user-mode apps only (no driver reinstall needed)
build.bat driver   # drivers only
```

App-only changes don't require reinstalling the drivers or rebooting.

## Pull requests

- Keep PRs focused; one logical change per PR.
- Match the existing C / Win32 style (C89-compatible declarations in driver code).
- Don't introduce external dependencies in the drivers or service.
- **Never commit:** built binaries (`.sys`, `.cat`, `.exe`), diagnostic logs, signing keys
  or certificates (`.pfx`, `.cer`, …), or any personal device identifiers. The `.gitignore`
  covers these — please don't override it.
- By contributing, you agree your contributions are licensed under the project's
  [GPL-2.0](LICENSE) license.

## Code of conduct

Be kind and constructive. Harassment or hostility isn't welcome here.

## A note on the kernel drivers

These are kernel-mode drivers. A bug can crash or destabilise a machine, so driver changes
get extra scrutiny and should be tested on real hardware before submitting. If you're not
set up to test kernel changes safely, user-mode (app/service) contributions are a great
place to start.
