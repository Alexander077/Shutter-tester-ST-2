# Shutter Tester ST-2 — Desktop Client App

A **Qt 6 / C++ desktop application for Windows** that provides a graphical interface to the **Shutter Tester ST-2** hardware device ([official website](https://shuttertesters.xyz)). It communicates with the device over a USB CDC (COM port) connection using the [Serial API](../serial%20API/docs/serial%20API%20docs.md).

Current version: **0.9.0**. The Windows installer is distributed through [GitHub Releases](https://github.com/Alexander077/Shutter-Tester-ST-2/releases).

---

## Screenshots

| Main window — measurement session | Report Style editor |
|---|---|
| <img src="docs/screenshots/1.png" width="480" alt="Main window with measurement results and detail charts"> | <img src="docs/screenshots/2.png" width="480" alt="Report Style editor with report and chart previews"> |

| Measurement report | Measurement charts in report |
|---|---|
| <img src="docs/screenshots/3.png" width="480" alt="Measurement report page"> | <img src="docs/screenshots/4.png" width="480" alt="Measurement charts embedded in the report"> |

---

## Features

- **Device Connection** — auto-detect available COM ports, connect/disconnect, and monitor connection status in the status bar; detects an unplugged cable while connected.
- **Echo / Ping** — verify connectivity and read firmware/hardware version information.
- **Light Setup** — real-time dual-sensor light level and quality monitoring with visual status indicators. Available in the main window sidebar and from the measurement error dialog to calibrate the light source before measuring.
- **Shutter Measurements** — run single or series of shutter speed measurements with:
  - **Frame sizes:** 35 mm, 6×4.5, 6×6, 6×7
  - **Shutter types:** Focal Plane — Horizontal, Focal Plane — Vertical, Leaf Shutter
  - **Speed series:** built-in Old Style and New Style (ISO) series, plus user-defined custom series
  - **Runs Per Speed:** configurable number of runs per speed
  - Automatic sequential run (**Start all**) with per-row **Measure** checkboxes, manual **Measure** / previous / next / stop / per-row clear controls
  - Focal plane data: exposure times from both sensors, measured shutter speeds, curtain travel time and speed, slit width
  - Leaf shutter: single-sensor measurement; curtain and slit-width data are hidden
  - Measurement error dialog with **Retry**, **Skip Speed**, **Stop Session** and **Open Light Setup**; completed runs are kept and partially measured speeds can be resumed
- **Results & Statistics** — results table with measured speeds, average exposure time/speed, **CV (EV/%)**, **Min-Max/Spread (EV)**, **Dev. EV**, progress and **PASS/WARN/FAIL** status per speed. The right-hand detail panel shows Min/Max/Avg values and interactive charts with a toggling legend.
- **WARN/FAIL Conditions** — configurable status rules for four speed ranges with a selectable metric: `Dev.`, `CV (%)`, `CV (EV)` or `Spread (EV)`, custom WARN/FAIL values, and a live summary in the sidebar.
- **Measurement Sessions** — save and restore sessions (`.stapp`, JSON): measurement parameters, speed series, raw runs, per-row measure flags, status rules, measurement timestamp and device info (name, serial number, firmware, hardware). Includes a Recent Sessions menu and prompts for unsaved changes.
- **Reports** — generate **PDF** and **HTML** reports or print directly. Report style profiles control colors, fonts, region scales, padding and logo; a chart style section controls chart appearance, with live report and chart previews. Profiles can be added, renamed, deleted and exported/imported; user profiles are preserved across application updates. Optionally embed measurement charts per speed/parameter (matrix selection), include the curtain table (focal plane only) and untested speeds.
- **CSV Export** — select speeds, columns for aggregates and/or raw runs, and optional session metadata. Separate saved selections for focal plane and leaf shutters.
- **Firmware Update (OTA)** — update the device firmware over the same USB serial connection with progress tracking and cancel support.
- **Date Format** — date and time formats for UI, reports, CSV and file names: system default or custom, with live preview.
- **Records Management (CRUD, API support, to be added in desktop app)** — save measurements to the device's non-volatile memory, load them back, view a list of stored records, and delete records.

---

## Installation (Windows)

Download the latest installer from the [GitHub Releases](https://github.com/Alexander077/Shutter-Tester-ST-2/releases) page:

1. Open the [Releases](https://github.com/Alexander077/Shutter-Tester-ST-2/releases) page and choose the latest release.
2. Download the installer asset (`Shutter Tester ST-2 App v<version> Setup.exe`).
3. Run the installer and follow the wizard.

- Per-user installation (`%LOCALAPPDATA%\Shutter Tester ST-2 App`), no administrator rights required.
- Creates Start Menu and Desktop shortcuts.
- Uninstalling keeps your settings by default and asks whether to also delete preferences and custom report styles.

---

## Dependencies

| Dependency | Version | Purpose |
|------------|---------|---------|
| **Qt** | 6.8+ | Application framework |
| **Qt Widgets** | 6.8+ | UI components |
| **Qt SerialPort** | 6.8+ | COM port communication |
| **Qt PrintSupport** | 6.8+ | Printing and PDF output |
| **Qt Charts** | 6.8+ | Data visualization (charts) |
| **CMake** | 3.16+ | Build system |
| **C++ compiler** | C++17 or later | MinGW-w64 64-bit |
| **NSIS** | optional | Windows installer |

---

## Build Instructions

### Prerequisites

1. Install **Qt 6.8+** with the **Widgets**, **SerialPort**, **PrintSupport** and **Charts** modules (for example Qt 6.11.0 with MinGW 64-bit and Ninja tools).
2. Install **CMake 3.16+**.

### Configure and build

Configure the build directory once, for example with Qt 6.11.0 and its MinGW toolchain:

```bat
set PATH=C:\Qt\6.11.0\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;%PATH%
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target all
```

The repository also includes helper scripts in [`build_scripts/`](./build_scripts/):

- `build_scripts\build_debug_qtenv.bat` — Debug build using `qtenv2.bat` from the Qt installation
- `build_scripts\build_release_qtenv.bat` — Release build using `qtenv2.bat`

> Adjust the Qt paths in the batch files to match your installation.

After a successful build, the executable is **Shutter Tester ST-2 App.exe** in the build directory. `assets/` and `default_report_style_config.json` are copied next to it automatically.

### Building the Windows installer (optional)

1. Run `install\create_payload.bat` — it collects the release executable, assets and default style seed into `install\payload\` and runs `windeployqt.exe`.
2. Compile `install\NSIS\Shutter Tester ST-2 App.nsi` with NSIS (via HM NIS Edit or `makensis`) — the installer is written to `dist\Shutter Tester ST-2 App v0.9.0 Setup.exe`.

---

## Project Structure

```
Shutter-Tester-ST-2-App/
├── CMakeLists.txt                       # CMake project file
├── main.cpp                             # Application entry point, wheel guard
├── mainwindow.h / .cpp / .ui            # Main window: measurements, sessions, reports, CSV
├── SerialController.h / .cpp            # Serial communication and firmware update state machine
├── ConnectionDialog.h / .cpp            # COM port selection and connection dialog
├── FirmwareUpdateDialog.h / .cpp        # Firmware update (OTA) dialog
├── MeasurementErrorDialog.h / .cpp      # Measurement error dialog (retry/skip/stop/light setup)
├── LightSetupLevels.h / .cpp            # Light level/quality rendering helper
├── StatusRules.h / .cpp                 # PASS/WARN/FAIL rules, speed ranges, serialization
├── WarnFailSettingsDialog.h / .cpp      # WARN/FAIL conditions editor
├── ReportSettingsDialog.h / .cpp        # Report style editor with report and chart previews
├── ReportStyleSelectionDialog.h / .cpp  # Style profile and measurement chart selection before export
├── ReportStyleStore.h / .cpp            # Report style storage (default seed + user profiles)
├── ReportChartStyle.h / .cpp            # Shared report chart styling and rendering
├── CsvExportDialog.h / .cpp             # CSV export configuration dialog
├── AppDateTime.h / .cpp                 # Date/time formatting helper
├── DateFormatDialog.h / .cpp            # Date and time format settings dialog
├── default_report_style_config.json     # Default report style profiles (shipped next to exe)
├── resources.qrc / resources.rc / version.rc.in # Icons, Windows resources, version info
├── assets/                              # Icons and HTML report template
├── build_scripts/                       # Windows build helper scripts
├── install/                             # NSIS installer scripts and payload preparation
├── dist/                                # Release installer builds
├── .gitignore
└── LICENSE                              # GNU GPL v3 license
```

---

## Communication Protocol

The application uses the JSON-based **Serial API** at **115200 baud** (8 data bits, no parity, one stop bit) over a COM port. Every command sent and every structured response received is a single-line JSON object terminated by `\n`.

The client uses the Echo, Light Setup, Measurement, Abort Operation and Firmware Update commands.

Full protocol documentation: [`serial API/docs/serial API docs.md`](../serial%20API/docs/serial%20API%20docs.md)

---

## User Settings and Data

- Application settings are stored per user in the Windows registry under `HKCU\Software\ShutterTester\ST-2 App` (Qt `QSettings`): measurement parameters, WARN/FAIL conditions, date formats, column widths, recent sessions, custom speed series, CSV export selections and the last report style profile.
- Report style profiles created by the user are stored in `%APPDATA%\ShutterTester\ST-2 App\report_style_configs.json`. Default profiles come from `default_report_style_config.json` next to the executable and are merged on load, so application updates do not overwrite user styles.
- Measurement sessions are saved as `.stapp` files (JSON) at a location chosen by the user.

---

## License

Copyright &copy; 2026 Alexander Litvinov  
This program is licensed under the **GNU General Public License v3.0**. See [LICENSE](LICENSE) for the full text.

Third-party attributions:

- **Qt framework** — Core, GUI and other modules are licensed under LGPLv3; **Qt Charts** is licensed under GPLv3.
- **Icons** — Uicons by [Flaticon](https://www.flaticon.com/uicons).
