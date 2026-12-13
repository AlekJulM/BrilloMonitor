# BrilloMonitor

**English** | [Español](README.es.md)

[![Build & Package Portable Binaries](https://github.com/AlekJulM/BrilloMonitor/actions/workflows/build.yml/badge.svg)](https://github.com/AlekJulM/BrilloMonitor/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform: Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011%20(x64%20%7C%20ARM64%20%7C%20x86)-0078D6.svg)](https://github.com/AlekJulM/BrilloMonitor/releases)

An ultra-lightweight global-hotkey brightness controller for **Windows 10 and Windows 11** (`x64`, `ARM64`, and `x86`), written in **pure zero-CRT C11 Win32 (`/NODEFAULTLIB`)**.

Controls both **external physical monitors** via **DDC/CI** (`dxva2.dll`) and **internal laptop displays** (`\\.\LCD` via `DeviceIoControl` with native `WMI` fallback), using **~64 KiB of private RAM** and **0.00% CPU** at idle — compiled into a **35 KiB** standalone executable with zero runtime dependencies.

![Native OSD Indicator](assets/osd.png)

---

## Highlights

- **Kernel-floor footprint:** The resident daemon holds **~64 KiB** Private Working Set (~808 KiB Commit), `0` GDI objects, `1` USER object, `0` disk writes, and `0%` CPU while sleeping on the Windows message queue.
- **Split two-role architecture (single 35 KiB binary):**
  - **Resident listener:** Only registers thread hotkeys (`RegisterHotKey`, no window) and manages a lock-free ring buffer in shared memory. Never loads `dxva2.dll`, `ole32.dll`, or graphics DLLs.
  - **Ephemeral engine (`-Motor`):** Spawned only during an adjustment burst, draws the native DPI-aware OSD in `< 0.4 ms`, coalesces rapid key bursts over the slow I2C/DDC bus so steps are never dropped and input never blocks, destroys the OSD after `900 ms`, and exits cleanly after `1.5 s` of inactivity.
- **Cursor-aware multi-monitor control:** Detects which display holds the mouse cursor (`TargetMode=Cursor`) and adjusts that screen, automatically recovering from monitor hot-plugging and power/sleep transitions.
- **Zero external dependencies:** Imports only `KERNEL32.dll`, `USER32.dll`, and `GDI32.dll`. Runs out of the box on any clean Windows 10/11 install — no `.NET`, no Electron, no `vcruntime` redistributable.

---

## Memory Comparison (measured on Windows 11 x64)

| Implementation | Private Working Set | Total Working Set | Commit Size | Handles | GDI / USER | Idle CPU |
|---|---:|---:|---:|---:|---:|---:|
| PowerShell + WinForms script | ~48,000 KiB | 66,519 KiB | 66,959 KiB | 431 | >30 | 0.000 s |
| C# `.NET` executable (`/noconfig`) | 628 KiB | 2,424 KiB | 9,544 KiB | 198 | 0 / 2 | 0.000 s |
| **BrilloMonitor (zero-CRT C11 Win32)** | **64–68 KiB** | **128–132 KiB** | **808–844 KiB** | **52** | **0 / 1** | **0.000 s** |

---

## Latency & Performance Benchmarks (Windows 11 x64)

Measured with `QueryPerformanceCounter`, `SendInput`, and `GetProcessIoCounters`:

| Metric | Measured Result | Notes |
|---|---:|---|
| **Internal startup (PE entry → hotkeys ready)** | **0.574 ms** | Median of 7 runs (`0.548 – 0.694 ms`) |
| **Full Windows launch (`CreateProcess`)** | **10.22 ms** | Median until both hotkeys are registered in the kernel |
| **Warm OSD draw latency (`WM_HOTKEY` → `GdiFlush`)** | **0.36 ms** (`359 µs`) | Median of 10 samples (drops to `176 µs` under continuous use) |
| **End-to-end latency with held modifiers (`SendInput` → OSD)** | **0.90 ms** (`899.5 µs`) | 8 of 10 samples under `1 ms` |
| **Cold first OSD (spawning the ephemeral engine)** | **10.3 – 27.0 ms** | First keypress after idle only |
| **Burst coalescing** | **20 keys → 1 write** | 20 rapid keypresses collapsed into 1 DDC/CI write and 1 enumeration |
| **Memory / resource leaks across bursts** | **0 bytes / 0 handles** | Exact `0` delta returning to idle after 4+ bursts of 20 keys |
| **Disk writes (`GetProcessIoCounters`)** | **0 ops / 0 bytes** | Both resident daemon and full engine lifecycle |
| **Compiled binary size** | **35.0 KiB** (`x64`/`ARM64`) | `32.5 KiB` on `x86`; `82.6 KiB` portable ZIP containing all 3 architectures |

---

## Quick Start

Download the latest `BrilloMonitor_Portable.zip` from [GitHub Releases](https://github.com/AlekJulM/BrilloMonitor/releases) and extract it anywhere.

| Default Hotkey | Action |
|---|---|
| `Ctrl + Alt + Win + 9` | Decrease brightness by `10%` |
| `Ctrl + Alt + Win + 0` | Increase brightness by `10%` |

1. **Try without installing:** Run `IniciarBrilloHotkeys.vbs` (auto-selects the native `x64`, `arm64`, or `x86` binary for your CPU).
2. **Start automatically with Windows:** Run `ActivarInicioConWindows.cmd`.
3. **Inspect live status, detected monitors, and memory usage:** Run `EstadoBrilloHotkeys.cmd`.
4. **Stop or remove from startup:** Run `DetenerBrilloHotkeys.cmd` or `QuitarInicioConWindows.cmd`.

> **Desktop monitors note:** Make sure **DDC/CI** is enabled in your monitor's built-in hardware OSD menu.

---

## Configuration (`config.ini`)

Customize hotkeys, step size, and target display behavior in `config.ini` (restart the daemon after saving):

```ini
[BrilloMonitor]
Step=10
HotkeyDown=Ctrl+Alt+Win+9
HotkeyUp=Ctrl+Alt+Win+0
ShowOSD=1
TargetMode=Cursor
EnableLog=0
```

- **`Step`**: Brightness increment per press (`1` to `100`).
- **`HotkeyDown` / `HotkeyUp`**: Combination of `Ctrl`, `Alt`, `Win`, `Shift` + key (`A-Z`, `0-9`, `F1-F24`, or hex virtual-key code such as `0x6D`).
- **`TargetMode`**:
  - `Cursor`: Adjusts the monitor currently under the mouse pointer (with automatic fallback).
  - `ExternalFirst`: Prioritizes external DDC/CI displays.
  - `All`: Adjusts all controllable displays simultaneously.
- **`ShowOSD`**: `1` shows the native OSD bar; `0` disables it.
- **`EnableLog`**: `0` by default (zero disk writes); `1` logs events to `hotkeys.log`.

---

## Command-Line Interface (CLI)

```bat
BrilloMonitorHotkeys.exe -Status           :: Show PID, memory usage, latencies, and detected displays
BrilloMonitorHotkeys.exe -AdjustDelta +10  :: Increase brightness by 10% and wait for driver confirmation
BrilloMonitorHotkeys.exe -AdjustDelta -10  :: Decrease brightness by 10% and wait for driver confirmation
BrilloMonitorHotkeys.exe -Stop             :: Drain in-flight work and exit the resident daemon
BrilloMonitorHotkeys.exe -Log              :: Start resident daemon with disk logging enabled
```

---

## Building from Source

Builds are **100% byte-for-byte deterministic** using the portable **Zig `0.15.2`** toolchain (providing `Clang`, `LLD`, resource compiler `rc`, and Win32 headers with no Visual Studio or Windows SDK install required):

1. Download [`zig-x86_64-windows-0.15.2.zip`](https://ziglang.org/download/) (`SHA-256: 3a0ed1e8799a2f8ce2a6e6290a9ff22e6906f8227865911fb7ddedc3cc14cb0c`).
2. Add `zig.exe` to your `PATH` or set the `ZIG_EXE` environment variable.
3. Run:

```bat
CompilarBrilloHotkeys.cmd        :: Build x64, x86, and arm64
CompilarBrilloHotkeys.cmd x64    :: Build a single architecture
```

GitHub Actions (`.github/workflows/build.yml`) automatically builds all three architectures, prints SHA-256 checksums, and packages `BrilloMonitor_Portable.zip` on every push and release tag.

---

## Project Layout

```text
├── BrilloMonitorHotkeys.c       # Zero-CRT entry point, hotkey resident daemon, IPC, and CLI
├── CompilarBrilloHotkeys.cmd    # Deterministic build script for x64, x86, and arm64
├── config.ini                   # Default configuration
├── src/
│   ├── brillo.h                 # Shared-memory IPC protocol and definitions
│   ├── motor.c                  # Ephemeral engine process, burst coalescing, and I/O thread
│   ├── monitor.c                # DisplayConfig topology, DDC/CI, and \\.\LCD IOCTL
│   ├── panel.c                  # Pure-C COM/WMI fallback for integrated laptop panels
│   ├── osd.c                    # Self-destroying DPI-aware Win32/GDI OSD overlay
│   ├── sistema.c                # INI parser, UTF-8 console, heap, and Win32 helpers
│   ├── memoria.c                # Freestanding memory primitives and PE security cookie
│   ├── division_x86.c           # 64-bit division helper for i686 builds
│   ├── manifest.rc              # Win32 resource script
│   └── BrilloMonitor.manifest   # Windows 10/11 compatibility & PerMonitorV2 DPI manifest
└── .github/workflows/build.yml  # Automated CI build and release packaging
```

## Contributing & Security

- Contributions, bug reports (including monitor models / DDC-CI quirks), and PRs are welcome — see [CONTRIBUTING.md](CONTRIBUTING.md).
- To report a security issue responsibly, see [SECURITY.md](SECURITY.md).

## License

Released under the [MIT License](LICENSE).
