# TPF Timetable Toolkit

[English](./README.md) | [简体中文](./README_zh.md)

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

**TPF Timetable Toolkit** is an all-in-one desktop & in-game companion toolkit for **Transport Fever 2** timetable modeling, running-time profiling, automated platform assignment, and batch timetable import/export.

## Features

- **Running Time Profiler & Global Corridors**: Record benchmark runs (express + all-stop, or a single fixed-stop pattern) in-game to infer accurate inter-station running times for any arbitrary stopping/passing combination and export Excel timetables.
- **Door Animation Library**: Automatically measure or manage per-vehicle door open/close animation durations so dwell-time calculations match actual in-game train behavior.
- **Power Standardization (Mod)**: Normalize locomotive/EMU power parameters in-game when needed for consistent ruler profiling.
- **Station Layout & Automated Platform Assignment**: Scan real in-game switch/throat topology, configure mainline rules and station-specific operating guidelines, automatically solve conflict-free platform & routing assignments, and inspect dynamic throat playback.
- **Batch Timetable Import & CSV Conversion**: Read Excel timetables and `*_list.xlsx` mappings, validate station/line IDs and platform indices, write directly to `.sav.lua` (with automatic backups), and batch-export UTF-8 CSV files.
- **Bilingual UI & Built-in Manual**: Full English / Simplified Chinese interface with a built-in user manual (`F1`) and automatic update checker.

## Repository Structure

```text
tpf-timetable-toolkit/
├── desktop/                       # Cross-platform Qt 6 (C++17) desktop application
│   ├── CMakeLists.txt
│   ├── tpf_timetable_toolkit.pro
│   ├── docs/                      # Built-in manuals (ZH & EN)
│   ├── resources/                 # Application icons & resources
│   ├── scripts/                   # Release packaging script (pack_release.ps1)
│   ├── src/                       # Application source code
│   └── third_party/QXlsx/         # Vendored QXlsx library (MIT)
└── mod/
    └── tpf2_timetable_toolkit_1/  # Transport Fever 2 companion Lua mod
```

## Quick Start

1. **Download the Release**: Get the latest package from [Releases](https://github.com/zm043/tpf-timetable-toolkit/releases) and extract it.
2. **Install the Companion Mod**: Copy `mod/tpf2_timetable_toolkit_1` to your Transport Fever 2 local `mods` directory (or subscribe on Steam Workshop), and enable it at the **bottom** of your save's mod load order.
3. **Create a Project**: Launch `tpf_timetable_toolkit`, create a `.tpft` project linked to your `.sav.lua` save file, and follow the built-in **User Manual (`F1`)** for step-by-step instructions.
   - Full English manuals are also available in [`desktop/docs/en/`](./desktop/docs/en/00_quickstart.md).

## Building from Source

### Prerequisites
- C++17 compiler (MSVC 2022+ on Windows, Clang on macOS)
- CMake 3.16+ & Ninja (or Qt Creator with `.pro`)
- Qt 6 (Core, Gui, Network, Widgets; plus OpenGLWidgets on Windows)

### Build Commands (CMake)

```bash
cd desktop
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Contact & Feedback

- **GitHub Issues**: [Report a bug or request a feature](https://github.com/zm043/tpf-timetable-toolkit/issues)
- **Email**: 15800733391@163.com

## License

This project is licensed under the [MIT License](./LICENSE).
See [THIRD_PARTY.md](./THIRD_PARTY.md) for third-party library licenses.
