# Quick Start & Workflow Overview

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

**TPF Timetable Toolkit** is a timetable modeling and automation suite for *Transport Fever 2*. It consists of a **desktop application** and an **in-game companion mod**, covering three core stages:

- **Ruler Profiling & Run-Time Estimation**: Record a non-stop benchmark train plus an all-stops train (or a single run if that speed ruler only uses one fixed stopping pattern) to estimate accurate point-to-point run times for any stop/pass-through combination.
- **Station Yard Modeling & Auto Platform Assignment (Optional)**: Solve conflict-free platform and throat routing assignments using real in-game switch topology, global corridors, and left/right-hand running rules, with dynamic playback and per-station rule overrides.
- **Batch Timetable Import & CSV Export**: Read Excel/CSV timetables via `<save name>_list.xlsx`, validate them, and write arrival/departure times—and optionally new/updated lines and terminal assignments—back to `.sav.lua`.

---

## 1. End-to-End Workflow

The left sidebar is organized top-to-bottom in the order you use each module. Starting from a fresh save:

```mermaid
flowchart TD
    A["Stage 0: Enable Companion Mod in-game (bottom of load order)"] --> B["Stage 1 · Setup<br/>Power Standardization (optional) + Create desktop project"]
    B --> E["Door Animation Library<br/>Auto-collect from save/rulers, or run all train types on a dedicated short test line"]
    B --> C["Stage 2A · Ruler & Profiling<br/>Record benchmark/all-stops runs → Review & import → Build Global Corridors (optional)"]
    B -.->|"Only needed for Auto Platform Assignment"| D["Stage 2B · Station Yard Layout (Optional)<br/>Scan station yards in-game → Sync, crop & merge yards"]
    C -.-> E
    C --> F["Export Reference Timetable<br/>Pick route on map and export XLSX with exact leg run times"]
    E --> F
    F --> G["Author Timetables (Excel)<br/>Fill arrival/departure times (Col 6 if using auto platform), maintain *_list.xlsx"]
    D -.-> H["Stage 3A · Auto Platform Assignment (Optional)<br/>Solve all stations → Playback → Mainline Inspection / Station Rules"]
    G -.->|"Use auto platform"| H
    H -.-> I["Stage 3B · Timetable Import / Batch CSV Export<br/>Validate & write .sav.lua → Reload save & confirm pending lines in-game"]
    G -->|"Skip auto platform & import directly"| I
```

---

## 2. Module Overview

| Stage | Page | Purpose | When to Use |
| :--- | :--- | :--- | :--- |
| **Setup** | **Power Standardization (Mod)** | Unify acceleration/braking curves across passenger trains in the same speed tier | Before starting a save or after adding vehicle mods (optional) |
| **Setup** | **Door Animation Library** | Store door open/close durations per train type for timetable run-time offsets | Before exporting reference timetables (auto-collect from save, or run on a dedicated short test line) |
| **Modeling** | **Ruler & Profiling** | Import benchmark recordings, inspect speed profiles, build global corridors, export reference XLSX | When building new lines, realigning tracks, or adding speed tiers |
| **Modeling** | **Station Yard Layout (Optional)** | Import and crop yard/throat topology, manage exits, merge co-located passenger/cargo stations | Only required if using Auto Platform Assignment; skip otherwise |
| **Scheduling & Export** | **Auto Platform Assignment (Optional)** | Solve platform & throat assignments, inspect conflicts with 120 FPS playback, edit station rules | When you want automated platform/throat conflict resolution; skip if assigning manually or by game default |
| **Scheduling & Export** | **Timetable Import** | Validate and write Excel/CSV timetables into `.sav.lua` (with optional line creation/updates) | When timetables are ready to import into the game |
| **Scheduling & Export** | **Batch CSV Export** | Export all workbook sheets referenced in `*_list.xlsx` to UTF-8 CSV files | When converting multi-sheet Excel timetables to UTF-8 CSV |

---

## 3. Core Mechanics

### 1. Silent Auto-Save & Automatic Snapshots
- Project data is stored in a `.tpft` (JSON) file. Every import, deletion, yard crop, or station rule edit is **saved automatically** (there is no manual Save button); the bottom status bar shows the latest save timestamp.
- Before destructive or major write operations (save sync, segment deletion, ruler merge), the app automatically creates rolling snapshots (up to 20) in `.tpft_backups/` alongside your `.tpft` file. Click **History Snapshots** in **Ruler & Profiling** to roll back at any time.

### 2. In-Game State vs. `.sav.lua` & Cache Management

The **in-game runtime memory state** and the **`.sav.lua` file on disk** are independent states. They synchronize only on two explicit actions:

- **In-Game → Disk (Save Game)**: Writes recorded trajectories, scanned station yards, and station/line IDs from game memory into `.sav.lua` so the desktop app can read them.
- **Disk → In-Game (Reload Save)**: *Transport Fever 2* does not hot-reload `.sav.lua` while running. Timetables, pending line imports, and cache cleanups written by the desktop app take effect in game memory only after you **reload the save**.

The top **`.sav.lua` Cache Bar** is shared across all pages and displays:
- Current `.sav.lua` file size;
- Four status badges: **Trajectories**, **Stations/Lines**, **Yards**, and **Pending Lines** (green = synced to `.tpft`; red/orange = unsynced data);
- Explicit **Refresh**, **Clear Trajectories**, and **Clear Yards** buttons.

> [!NOTE]
> **Cache Cleanup & In-Game Performance**  
> What impacts in-game frame rate is large trajectory or yard scan data remaining in **in-game memory** (the engine deep-copies script state between simulation and GUI threads on every tick). Once badges turn green (synced to `.tpft`), clearing caches will not lose any project data:
> - **If you plan to reload the save**: Clear directly from the desktop app's top cache bar.
> - **If you plan to keep playing without reloading**: Clear from the bottom of the in-game **Timetable Assistant** window and save your game to free in-game memory immediately.

---

## 4. Common Shortcuts

| Shortcut | Scope | Action |
| :--- | :--- | :--- |
| `F1` | Anywhere in project window | Open built-in User Manual at the current page's section |
| `Esc` | Ruler & Profiling (Export/Delete mode), Station Yard Layout (Lasso mode) | Exit active tool mode |
| `Space` | Auto Platform Assignment (Station playback) | Play / pause playback |
| `←` / `→` | Auto Platform Assignment (Station playback) | Step backward / forward |
| Scroll / Drag | All map & yard canvases | Zoom / pan |
