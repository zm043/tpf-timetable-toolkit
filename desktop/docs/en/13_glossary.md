# Glossary

Several terms — especially different meanings of "line" — appear across profiling, platform assignment, and timetable import. For example, in-game line `R1` runs 2 trips per hour along Global Corridor `North` via `Hill` to `West`: the second trip is not a second in-game line, and crossing two corridors does not require splitting into two in-game lines.

---

## 1. Core Concepts

| Term | Meaning | Where Used |
| :--- | :--- | :--- |
| **Game Line** | An actual line in the game's Line Manager with a unique integer `lineId` and ordered stops | `*_list.xlsx` Col A, `_line.xlsx` |
| **Global Corridor** | A user-defined trunk sequence of stations/`#` nodes on the Profiler map (e.g. `North`) | [Profiler](./04_profiler.md), Timetable Col 6 (F), [Auto Platforms](./06_platform_scheduler.md) |
| **Physical Segment** | Real track alignment between two adjacent nodes; speed envelopes are shared across rulers | [Profiler](./04_profiler.md) |
| **Benchmark Train / Ruler** | Single test train recorded in-game / speed-tiered running-time model built from recordings | [Companion Mod](./01_mod_setup.md), [Profiler](./04_profiler.md) |
| **Trip / Timetable Group** | One complete set of arrival/departure times for a stop sequence (e.g. `Run01`, `Run02` under `R1`) | Timetable sheets, [Timetable Import](./07_timetable_import.md) |
| **Route / Turnaround Cycle** | Ordered chain of stops, pass-throughs, and turnarounds selected when exporting reference sheets | [Profiler](./04_profiler.md) export mode |
| **`#` Waypoint (Junction)** | Track waypoint starting with ASCII `#`; pass-through only for distinguishing routes | [Companion Mod](./01_mod_setup.md), [Profiler](./04_profiler.md) |
| **Throat / Route** | Switch interlocking area at a station end / specific track path locked by a train | [Station Yards](./05_station_layout.md), [Auto Platforms](./06_platform_scheduler.md) |
| **Track / Platform** | Any track through a station (including platformless `I / II`) / positive-integer stopping platform | [Station Yards](./05_station_layout.md), [Auto Platforms](./06_platform_scheduler.md), Timetable Col 5 |
| **Station Rules / Train Lock** | Batch track constraints by direction/train / manual track lock for a single train | [Auto Platforms](./06_platform_scheduler.md) |
| **Sync Stamp** | Marker in `.sav.lua` showing a batch has been imported into `.tpft` (not a backup) | Desktop top cache bar |
| **Pending Lines** | Line creations, overwrites, or platform changes written to `.sav.lua` awaiting in-game confirmation | [Companion Mod](./01_mod_setup.md) Line Import, [Timetable Import](./07_timetable_import.md) |

---

## 2. What to Do After "Import Succeeded"

- **After importing rulers or station yards**: Verify the map in the desktop app, then clear cache in-game (if continuing to play) or on desktop (if exiting/reloading).
- **After writing platforms back to Excel**: Spot-check Column 5 (the game save is not modified yet), then go to **Timetable Import**.
- **After writing timetables to `.sav.lua`**: Reload the save in-game; confirm any pending lines and save (brand-new lines require Pass 2 after refreshing IDs).

Need troubleshooting? Check [FAQ](./08_faq.md), or return to [Quick Start](./00_quickstart.md).
