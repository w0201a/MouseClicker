# MouseClicker

A portable Windows x64 auto clicker written in C using native Win32/GDI. The interface is in Chinese. No additional application runtime is required.

[中文说明](README.md) · [Download v1.3.2](https://github.com/w0201a/MouseClicker/releases/tag/v1.3.2) · [Version comparison](docs/VERSIONS.md) · [Registry paths](docs/REGISTRY.md) · [Release details](docs/RELEASE-1.3.2.md) · [Usage](docs/USAGE.md)

## Features

- Independent left, middle and right click profiles, including simultaneous operation.
- Single-key and multi-key bindings, mouse X1/X2 side buttons, and shared bindings between profiles.
- Toggle, hold-to-run, or hold-binding-plus-output-mouse-button activation.
- An unbound profile is always disabled.
- Adjustable frequency from 0.001 to 1000 clicks/second, interval jitter, fixed offsets and random position ranges.
- Tray hiding, normal close-to-exit behavior, local configuration and full-process recovery.

Default bindings are F6/F7/F8 at 10 clicks/second. F12 stops all profiles. Download and extract the Windows x64 ZIP, then run `MouseClicker.exe` from a writable directory.

## Status

**v1.3.2 is a single-EXE preview released on December 11, 2026.** It restarts from v1.3.0 and was published after the older v1.4.0 experimental preview; it uses ordinary Win32 input and does not include that branch's driver or window-message output. It adds per-user sign-in startup, start-in-tray behavior and registry-backed preferences. No adjacent INI is required; a legacy INI can be imported once. Public executables contain generic defaults, while a private build can embed personal initial settings. Later edits stay in the current Windows account. The user reports about 1000 clicks/second combined across three buttons; per-button rates, CPU below 2% and long-running stability remain unverified. See [release details](docs/RELEASE-1.3.2.md) and [known issues](docs/KNOWN_ISSUES.md).

## Registry and logs

| Purpose | Location | Value |
| --- | --- | --- |
| Per-user preferences | `HKEY_CURRENT_USER\Software\MouseClicker\Restart` | `Settings`, `REG_BINARY` containing ASCII configuration bytes |
| Sign-in startup | `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run` | `NativeMouseClicker.Restart`, `REG_SZ`, `"full executable path" --autostart` |
| Diagnostic file | `%LOCALAPPDATA%\MouseClicker\MouseClicker.diagnostic.log` | Bounded to approximately 512KiB |

Generic first-run defaults show the window and do not enable sign-in startup. Startup visibility is controlled separately by `start_hidden`. No clicks resume automatically. Existing saved preferences take precedence. See [registry and migration details](docs/REGISTRY.md).

## Build

Use PowerShell and a Windows x64 MinGW-w64 GCC toolchain with `windres.exe`:

```powershell
.\build.ps1 -Compiler 'C:\msys64\ucrt64\bin\gcc.exe' -NoDeploy
.\package.ps1 -Version '1.3.2'
```

The build script can discover GCC from PATH or `CC`. See [building instructions](docs/BUILDING.md). CI builds the application without launching it or injecting desktop input.

## License

[MIT](LICENSE). Contributions and issue reports are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md).
