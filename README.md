# OpenBattery

A lightweight, open-source Windows 11 system-tray battery monitor for the **Ajazz AJ139 V2 MC** (2.4G dongle & USB wired), **Tecware Pulse Elite** wireless mouse (2.4G dongle), and **Bluetooth** devices.

Built in pure **C++20 / Win32 / C++/WinRT** with zero external runtime dependencies—resulting in a ~280 KB executable that idles at ~2.5 MB private RAM in Windows 11 Efficiency Mode.

## Features

- **Ajazz AJ139 V2 MC (2.4G Dongle & USB Wired):** Polls the receiver (`VID:PID A8A5:2255`) or wired interface (`A8A4:2255`, preferred when both are attached) on HID usage page `0xFF01` (usage `0x0010`) directly via Win32 overlapped HID reports for battery level and charging status (`⚡`)—no vendor software required.
- **Tecware Pulse Elite (2.4G Dongle):** Polls the Sino Wealth receiver (`VID:PID 258A:002F`, HID usage page `0xFF00`) directly via Win32 HID feature reports—no vendor software required.
- **Bluetooth Battery Support:** Reads `System.Devices.AepBattery_Level` for connected Bluetooth devices that report a valid battery level (`0–100%`) via Windows Enumeration APIs.
- **Windows 11 Tray & Flyout UI:**
  - Crisp, DPI-aware percentage digits directly in the system tray.
  - Mica backdrop flyout with rounded corners, Windows system light/dark theme detection, dynamic multi-device row resizing, and color-coded battery bars on left-click.
  - Remembers per-device last-known mouse battery levels across restarts/sleep (shown with `'` when sleeping).
- **Smart Alerts:**
  - Startup check that notifies you if no supported wireless mouse is detected or connected.
  - Low-battery balloon warning (default `20%`) with recharge hysteresis, automatically suppressed while charging.
- **Built-in Autostart Toggle:** Right-click the tray icon → **Start with Windows** to enable or remove startup cleanly.
- **Game-Friendly & Lightweight:** Runs at `BelowNormal` priority with Windows 11 Efficiency Mode (EcoQoS), cached HID handles (no redundant device enumerations during steady-state polling), adaptive polling intervals (30 s / 90 s / 5 min), and zero idle disk writes.

## Download & Usage

Download the latest `OpenBattery.exe` from [**Releases**](https://github.com/denniiyyy/OpenBattery/releases/latest), or build it from source below.

1. Run `OpenBattery.exe` (single-instance; runs silently in the system tray).
2. **Left-click** the tray icon to open the battery flyout.
3. **Right-click** the tray icon for:
   - **Refresh now**
   - **Start with Windows** (adds/removes `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\OpenBattery`)
   - **Exit**

## Configuration

Settings are stored in `%APPDATA%\OpenBattery\settings.ini`:

```ini
[settings]
poll_seconds=0    ; 0 = adaptive (30s/90s/300s), or fixed interval in seconds (>= 5)
warn_percent=20   ; low-battery alert threshold (1–90)
dark_mode=2       ; 0 = light, 1 = dark, 2 = follow Windows theme
alert_sound=0     ; 1 = play system warning beep on low battery
debug_log=0       ; 1 = write %APPDATA%\OpenBattery\debug.log (capped at 64 KB)
```

## Building from Source

### Requirements
- Windows 10/11 SDK
- Visual Studio (MSVC with C++20 support)
- CMake 3.20+ and Ninja

### Build
```bat
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Or run `build.bat` (update the `vcvars64.bat` / CMake paths inside if your Visual Studio installation differs). Output is written to `bin\OpenBattery.exe`.

## Project Structure

```text
OpenBattery/
├── CMakeLists.txt
├── build.bat
├── src/
│   ├── main.cpp        # Entry point, event-driven poll worker, tray & alerts
│   ├── ajazz.h         # Ajazz AJ139 V2 MC 2.4G/USB HID battery provider
│   ├── sinowealth.h    # Tecware Pulse Elite 2.4G HID battery provider
│   ├── ble.cpp         # Bluetooth AEP battery provider
│   ├── tray.h          # GDI+ tray icon rendering & context menu
│   ├── flyout.h        # Windows 11 Mica popup UI
│   ├── store.h         # Thread-safe battery store & settings structs
│   └── settings.cpp    # INI persistence & Windows Run-key autostart
└── test/               # Standalone HID & icon test harnesses
```
