# Contributing to BrilloMonitor

Thanks for your interest in contributing to **BrilloMonitor**!

## Design Principles

BrilloMonitor is intentionally engineered for minimal resource usage and zero external runtime dependencies:

- **Zero CRT (`/NODEFAULTLIB`):** Keep the code freestanding C11 using only Win32 APIs (`KERNEL32.dll`, `USER32.dll`, `GDI32.dll` statically linked; optional APIs like `dxva2.dll` / `ole32.dll` dynamically loaded only in the ephemeral `-Motor` process).
- **Zero idle overhead:** The resident process must keep 0% idle CPU, minimal Private Working Set (~64 KiB), and 0 disk writes unless logging is explicitly enabled.
- **Multi-architecture support:** Changes must compile cleanly for `x64`, `x86`, and `arm64` via `CompilarBrilloHotkeys.cmd`.

## How to Contribute

1. Fork the repository and create a branch from `main`.
2. Build all three targets locally with Zig `0.15.2`:
   ```bat
   CompilarBrilloHotkeys.cmd
   ```
3. Verify behavior on Windows (`-Status`, `-AdjustDelta +10`, `-AdjustDelta -10`, `-Stop`) and confirm no handle/memory growth across bursts.
4. Open a Pull Request describing the problem, your fix, and the Windows version / monitor hardware you tested on.

## Reporting Hardware / Monitor Issues

DDC/CI behavior varies widely across monitor vendors. When filing an issue, please include:

- Windows version and architecture (`x64` / `ARM64` / `x86`)
- Monitor model(s) and connection type (HDMI / DisplayPort / USB-C / internal laptop panel)
- Output of `BrilloMonitorHotkeys.exe -Status`
