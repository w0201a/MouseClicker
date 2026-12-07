# MouseClicker

A portable Windows x64 auto clicker written in C using native Win32/GDI. The interface is in Chinese. No additional application runtime is required.

[中文说明](README.md) · [Download preview](https://github.com/w0201a/MouseClicker/releases) · [Usage](docs/USAGE.md) · [Known issues](docs/KNOWN_ISSUES.md)

## Features

- Independent left, middle and right click profiles, including simultaneous operation.
- Single-key and multi-key bindings, mouse X1/X2 side buttons, and shared bindings between profiles.
- Toggle, hold-to-run, or hold-binding-plus-output-mouse-button activation.
- An unbound profile is always disabled.
- Adjustable frequency from 0.001 to 1000 clicks/second, interval jitter, fixed offsets and random position ranges.
- Adjustable button-down duration, independently scheduled releases, and local submission-rate counters. These counters do not measure what the game receives.
- Tray hiding, normal close-to-exit behavior, local configuration and full-process recovery.
- Optional dynamically loaded Interception output, with explicit dependency/driver/device states. See [driver setup](docs/DRIVER.md) and [third-party licensing](THIRD_PARTY.md).

Default bindings are F6/F7/F8 at 10 clicks/second. F12 stops all profiles. Download and extract the Windows x64 ZIP, then run `MouseClicker.exe` from a writable directory.

## Status

**v1.4.1 is a preview.** It fixes PowerShell script-policy errors in the setup launchers and skips reinstalling matching existing drivers. The configured steady-state working-set ceiling is 10MiB, with temporary startup/editing exceptions. This is a configuration target, not a verified upper bound for every environment. CPU usage below 2% and an actual rate of 1000 clicks/second are not guaranteed. Hardware compatibility and long-running behavior still need validation; see [known issues](docs/KNOWN_ISSUES.md).

Driver mode requires a separately obtained upstream library and system driver installation, administrator approval and a reboot. It is not a physical USB HID device and does not guarantee that every target accepts its output. No third-party driver binaries are bundled, and their licensing is separate from this project's MIT license. Driver mode does not silently fall back to SendInput when unavailable.

Use `prepare-driver.cmd`, then `install-driver.cmd` for first-time setup. These launchers apply the script execution policy only to their child process; they do not modify persistent user or system policy. Group Policy still takes precedence. An already installed driver does not need to be reinstalled after reboot.

## Build

Use PowerShell and a Windows x64 MinGW-w64 GCC toolchain with `windres.exe`:

```powershell
.\build.ps1 -Compiler 'C:\msys64\ucrt64\bin\gcc.exe' -NoDeploy
.\package.ps1 -Version '1.4.1'
```

The build script can discover GCC from PATH or `CC`. See [building instructions](docs/BUILDING.md). CI builds the application without launching it or injecting desktop input.

## License

[MIT](LICENSE). Contributions and issue reports are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md).
