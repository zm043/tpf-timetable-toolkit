# Quick Start & Overall Workflow

**TPF Timetable Toolkit** is a timetable modeling and automation toolchain for **Transport Fever 2**, consisting of a **Desktop Application** and an **In-Game Companion Mod** covering running-time profiling, station yard modeling, automated platform assignment, and batch timetable import/export.

> [!IMPORTANT]
> **Before you begin, please note two things:**
> 1. **Install the Companion Mod**: Search **`timetable toolkit`** on the Steam Workshop, subscribe to and enable the companion mod, and move it to the **very bottom** of your savegame's mod load order (the `mod/` folder in this GitHub repository is for backup and source reference only). Writing timetables also requires a compatible in-game timetable mod.
> 2. **Keep the App Updated**: The desktop app includes built-in automatic update checking. Whenever an update is pushed, please be sure to update to the latest version.

> [!NOTE]
> **Scope Boundaries:**
> - This toolkit does **not** include automatic timetable scheduling/generation, nor does it include a train diagram (stringline) editor. Timetable diagramming should be done in dedicated external software.
> - The author personally uses [qETRC](https://github.com/CDK6182CHR/qETRC), though any compatible software works. For convenience, the toolkit includes a built-in one-click **CSV Batch Conversion** utility tailored for qETRC and similar tools.

---

## 1. Overall Workflow

The desktop sidebar is organized into three stages. A full workflow from scratch looks like this:

```mermaid
flowchart TD
    A["Stage 0: Enable Companion Mod In-Game (Bottom of Load Order)"] --> B["Stage 1 · Setup<br/>Power Standardization (Optional) + Create Desktop Project"]
    B --> E["Door Animation Library<br/>Auto-extract from save/rulers, or measure on a short test line"]
    B --> C["Stage 2A · Ruler & Profiling<br/>Record benchmark/all-stop runs → Import & review → Global Corridors (Optional)"]
    B -.->|"Only needed for Auto Platform Assignment"| D["Stage 2B · Station Yards (Optional)<br/>Scan all yards in-game → Sync, crop, merge co-located hubs"]
    C -.-> E
    C --> F["Export Reference Sheet<br/>Select route in Profiler and export accurate inter-station XLSX"]
    E --> F
    F --> G["Author Timetables Externally (e.g. qETRC / Excel)<br/>Fill arrival/departure times (Col 6 if auto platforms) & maintain *_list.xlsx"]
    D -.-> H["Stage 3A · Auto Platform Assignment (Optional)<br/>Solve all stations → Replay throats → Write back to Excel Col 5"]
    G -.->|"Need Auto Platform Assignment"| H
    H -.-> I["Stage 3B · Timetable Import<br/>Validate & write .sav.lua → Reload save & confirm pending lines"]
    G -->|"Skip Auto Platform Assignment"| I
```

### Choose Your Usage Mode

You do not need to run every module. Pick the combination that matches your workflow:

| Category | Mode / Feature Group | Modules & Flow | Best For |
| :--- | :--- | :--- | :--- |
| **Usage Mode 1** | **Pure Timetable Import** | [Project & Save](./09_project.md) → [Companion Mod](./01_mod_setup.md) (Refresh IDs) → [Excel Format](./11_excel.md) → [Timetable Import](./07_timetable_import.md) | You already have Excel/CSV timetables and only want to write them into the save (you may also use the standalone legacy tool [tpf2_autofill](https://github.com/zm0423/tpf2_autofill)) |
| **Usage Mode 2** | **Profiling + Timetable Import (No Auto Platforms)** | [Ruler & Profiling](./04_profiler.md) → External Diagramming → [Timetable Import](./07_timetable_import.md) | You want accurate measured running times for diagramming, while assigning platforms manually or letting the game assign defaults |
| **Usage Mode 3** | **Full Workflow + Auto Platform Assignment** | [Ruler & Profiling](./04_profiler.md) (keep pass-through times & global corridors) → [Station Yards](./05_station_layout.md) → [Auto Platform Assignment](./06_platform_scheduler.md) → [Timetable Import](./07_timetable_import.md) | Complex networks/hubs where you want conflict-checked platform and throat routing |
| **Bonus Group 1** | **Accuracy Enhancements (Optional)** | [Door Animation Library](./03_door_anim.md) + [Power Standardization](./02_standardizer.md) | Account for real vehicle door open/close times and unify acceleration across same-speed rolling stock for higher timing precision |
| **Bonus Group 2** | **External Diagramming Utility** | [CSV Batch Conversion](./07_timetable_import.md) | Convert multiple Excel sheets listed in `*_list.xlsx` into UTF-8 CSV files in one click for qETRC or other tools |

---

## 2. Core Mechanics

### 1. In-Game vs. External Save Synchronization (Essential)

> [!IMPORTANT]
> **The save loaded in-game (memory) and the `.sav.lua` file on disk that the desktop app reads/writes are NOT synchronized in real time:**
> - **Saving the game** syncs in-game state → external `.sav.lua`.
> - **Loading a save** syncs external `.sav.lua` → in-game memory.
>
> Always keep track of whether your latest state lives inside the game or on disk so you never overwrite and lose data.
>
> **Standard recording & cleanup workflow:**
> 1. Record trajectories / scan yards / refresh IDs in-game;
> 2. **Save the game** to write data to disk;
> 3. Import and verify in the desktop app;
> 4. **Clear cache**: if you plan to keep playing and save later, **clear cache inside the in-game assistant** (and save); if you are exiting the game or reloading the save, **clear cache from the desktop top bar** so no data is lost.

### 2. Automatic Silent Save & History Snapshots

- Desktop projects are stored as `.tpft` (JSON) files. All imports, deletions, yard crops, and station rules are **auto-saved silently** (no manual Save button); the status bar shows the last save timestamp.
- Before key disk mutations, up to 20 rolling snapshots are stored in `.tpft_backups/` next to the project file and can be restored via **Ruler & Profiling → History Snapshots**. See [Backup & Recovery](./12_recovery.md) for cross-file recovery.

### 3. Timing Accuracy & Freight Train Note

> [!WARNING]
> **Note on Real-World In-Game Deviations:**  
> Even with 5Hz trajectory profiling and throat modeling, actual in-game runs can still exhibit minor deviations caused by:
> - Throat speed-limit design differences across switches and routes;
> - Signal placement differences on different station approach tracks;
> - Freight train weight variations depending on cargo load.
>
> Always leave appropriate schedule margin when authoring timetables and verify actual runs in-game.

> [!TIP]
> **Looking for Freight Timetable Feedback:**  
> The author currently has no practical experience scheduling freight trains. Freight running times can vary depending on cargo load weight. If you regularly build freight timetables, feel free to reach out via GitHub Issues or Bilibili to discuss potential targeted optimizations.

---

## 3. Common Shortcuts

| Shortcut | Scope | Action |
| :--- | :--- | :--- |
| `F1` | Any desktop page | Open the built-in manual and jump to the current page's guide |
| `Ctrl+F` / `⌘F` | Built-in manual | Search the entire manual in the current language (`Enter` for next match; clear to restore TOC) |
| `Esc` | Profiler (export/delete mode), Station Yards (lasso mode) | Exit the current special mode |
| `Space` | Auto Platform Assignment (station replay) | Play / Pause dynamic replay |
| `←` / `→` | Auto Platform Assignment (station replay) | Step backward / forward in time |
| Mouse Wheel / Drag | All map & yard canvases | Zoom / Pan |

---

## 4. Roadmap (Planned Features)

The following features are planned for upcoming releases:

- **Transport Fever 3 Support**: Full workflow adaptation for Transport Fever 3.
- **In-Project Save Switching**: Switch the linked save file inside an existing `.tpft` project without recreating the project.
- **Standalone Waypoint Management & Merge-Before-Split**: Manage and merge widely separated waypoints independently before splitting existing track segments, removing the need to delete and re-record old segments.
