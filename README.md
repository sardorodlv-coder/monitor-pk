# Monitor PK

Live CPU, GPU and SSD load and temperature, right next to the Windows clock.

![Monitor PK](docs/bar.png)

[Русская версия](README.ru.md)

- Three rings on the taskbar: load in percent, temperature below it. Green is normal, yellow is warm, red is hot.
- Click the rings for graphs and settings: what to show, colour limits, update interval, language (Russian or Uzbek).
- Small: a 370 KB native C++ program, about 0.03 % CPU and 7 MB of memory on the author's PC. Nothing is polled while the screen is off or the PC is locked.
- No accounts, no telemetry, no network access.

![Details window](docs/details.png)

## Install

Download `MonitorPK_Setup_*.exe` from [Releases](../../releases/latest) and run it. Windows asks for administrator permission once: the CPU temperature needs a driver and a small service. The installer is not code-signed, so SmartScreen may warn about an unknown publisher.

64-bit Windows 10 or 11. The interface is in Russian and Uzbek.

## What works where

| | |
|---|---|
| CPU load, GPU load, disk activity | any PC |
| CPU temperature | Intel, AMD family 10h and newer (all Ryzen). Windows 10 1809 or later |
| GPU temperature | when the graphics driver reports it to Windows, as in Task Manager |
| SSD temperature | NVMe; SATA drives may not report it |

Tested on Windows 11 (build 26300) with a Core i5-12400F, Radeon RX 580 and Lexar NQ790. **Not yet tested on real hardware:** Windows 10 (only on a mock taskbar) and AMD processors (formulas follow Linux k10temp and LibreHardwareMonitor). Reports are welcome in [Issues](../../issues).

## How it works

- **Windows 11.** A tiny module is loaded into Explorer through the public XAML Diagnostics API. It only adds a margin to the clock button; Windows moves the icons itself. The rings are drawn by Monitor PK in its own process. If the program exits or crashes, the margin is removed.
- **Windows 10.** The window list is shortened and the rings sit left of the tray icons. No code is loaded into Explorer.
- **CPU temperature** is read by the `MonitorPkSensor` service through the signed [PawnIO](https://pawnio.eu) driver. The service can only read the temperature and stops itself 30 seconds after the program closes.
- GPU data comes from D3DKMT, disk data from the drive itself. No administrator rights needed for those.

## Build

Visual Studio Build Tools with C++ and Windows SDK 10.0.26100, plus Inno Setup 7 for the installer.

```
tools\build.cmd      program only
tools\release.cmd    program and installer
```

The first build downloads PawnIO and its modules from their official GitHub releases and checks SHA-256.

## Author

Made by Sardor Odilov, who also makes [TOD AI](https://temirodam.uz): turn on and control your PC from your phone.

## License

[MIT](LICENSE). Third-party parts keep their own licenses, see [THIRD_PARTY.md](THIRD_PARTY.md).
