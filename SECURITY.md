# Security Policy

## Reporting a vulnerability

OpenMagic ships kernel-mode drivers, so security reports are taken seriously. If you find a
vulnerability, please **open a private security advisory** on GitHub (Security → Report a
vulnerability) rather than a public issue, so it can be fixed before disclosure.

Please include:
- A description of the issue and its impact
- Steps to reproduce
- The OpenMagic version and your Windows version

## Driver signing & trust

OpenMagic's drivers are currently distributed **test-signed**. To load them, Windows must be
in test-signing mode (`bcdedit /set testsigning on`), which requires Secure Boot to be off.

This is a deliberate, documented trade-off — there is no free path to a CA-trusted kernel
driver signature (see the README's *Driver signing* section). Test mode lets any test-signed
driver load, which is a lower security posture than a fully locked-down machine. If that is
not acceptable for your environment, do not install until signed releases are available.

**Verifying what you run:** the project is fully open source. Builds are reproducible from the
tagged source with the Enterprise WDK. Always download releases from the official
[Releases](https://github.com/bmage95/OpenMagic/releases) page, and check that the source you
build matches the tag.

## Supported versions

Only the latest release receives security fixes.
