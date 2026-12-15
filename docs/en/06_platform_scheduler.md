# Auto Platform Assignment (Optional Module)

This page assigns platforms and throat routes using real switch topology, Global Corridors, and your Excel timetables. Any unresolved conflicts require manual review.

> [!NOTE]
> If you prefer assigning platforms manually or letting the game assign defaults, you can **skip both Station Yard Layout and this page** and go straight to [Timetable Import](./07_timetable_import.md) (Column 6 can stay blank).

> [!IMPORTANT]
> - **File Configuration Required**: Make sure `*_list.xlsx` and your timetable sheets are properly configured before using this page — see [Excel Authoring & File Format](./11_excel.md).
> - **Conflict Detection Scope**: This solver checks **station platform allocation and throat routing conflicts only**. It does **not** detect conflicts inherent in the timetable itself (such as mainline rear-end collisions, single-track meets, or mistimed schedules); you are responsible for checking and resolving timetable-level conflicts yourself.

---

## 1. Three Prerequisites

Before clicking **Start Platform Assignment (All Stations)**, confirm:

1. **Global Corridors exist** in **Ruler & Profiling** for all lines used by your trains.
2. **Station Yards are imported** in **Station Yard Layout** (with co-located passenger/freight hubs merged if they share throats).
3. **`*_list.xlsx` and Column 6 are filled**: Working directory and `*_list.xlsx` are configured on the **Timetable Import** page, and every arrival row (Row 2+) in every timetable sheet has a valid Global Corridor name in **Column 6**.

---

## 2. Overview & Core Parameters

### 1. Parameters & Safety Protections

| Parameter | Default | Meaning & Tuning |
| :--- | :---: | :--- |
| **Traffic Side** | `Left-hand` | Default in/out direction on double-track exits (switch to `Right-hand` for EU/US rules) |
| **Throat Occupancy** | `40 s` | Duration a stopping train locks throat switches on arrival or departure |
| **Pass-Through Exit** | `25 s` | Throat exit duration for non-stop passing trains (**pass-through entry always retains full 40 s protection** to prevent signal slowdowns) |
| **Same-Platform Headway** | `40 s` | Minimum target gap between departure and next arrival on the same platform (hard floor `min(target, 15s)`) |
| **Throat Margin** | `Enabled · 5 s` | Extra jitter buffer added on top of throat occupancy |

> [!TIP]
> **Built-in Physical Rules:**
> - **3D Grade Separation**: Pure geometric crossings with elevation difference `> 5 m` pass freely; shared nodes/edges always conflict.
> - **Elastic Compression**: If conflicts occur under default parameters, the solver drops margin first and steps down in `-5 s` increments (default floor `25 s`), clearly marking all compressed events (**pass-through entry protection is never compressed**).
> - **Pass-Through Priority**: Non-stop passing trains lock their through paths first; stopping trains support same-side turnarounds (zero-dwell pass-throughs cannot reverse out the same end).

### 2. Solving & "View Pending Stations"
- Click **Start Platform Assignment (All Stations)** (`#` waypoints are skipped automatically).
- Map station colors: **Green** (0 conflicts, no review needed), **Yellow** (elastic compression or review hint), **Red** (unresolved physical conflict or data error).
- Click **View Pending Stations** to inspect all flagged stations and double-click any row to jump directly to its detail view.

---

## 3. Station Detail View & Dynamic Throat Replay

1. **Central Throat Canvas**: Animates arrivals (blue), dwell, departures (orange), and non-stop passes (purple), highlighting physical conflicts in **solid red**.
   - **Track Labels**: Platformed tracks use Arabic numerals matching in-game platforms 1:1; **platformless through mainlines** are labeled with Roman numerals **`I / II / III / IV`**.
2. **Bottom Timeline**: Click any event block to jump to that moment (**red = conflict**). Shortcuts: **`Space`** Play/Pause, **`←` / `→`** Step.
3. **Right Train Tree**: Chronological list of arrivals, departures, and pass-throughs with assigned tracks.

---

## 4. Manual Overrides: Mainline Check, Station Rules & Train Locks

Most stations need zero manual tweaks. For curved throats, branch spurs, or custom operating habits (all auto-saved to `.tpft`):

### 1. Mainline Check Editor
Click **Mainline Check** in the station detail view:
- **Tab 1 — Mainline Identification**: Usually leave on Auto; if needed, designate entry/exit mainlines or check **No Through Mainline** for non-through branch directions.
- **Tab 2 — Pass-Through Settings** (the key tab for manual tuning):
  1. **Auto**: Read-only view of auto-inferred through paths;
  2. **Station-Wide**: Fix Left→Right / Right→Left through tracks;
  3. **Per-Direction**: Override specific physical entry→exit pairs only (supports platformless mainlines `I / II`).
- Live trial-solving validates edits before saving; supports **Revert**, **Restore Full Auto** (keeps station rules and train locks), and **Confirm Changes**.

### 2. Station Rules (`⚙`) & Single-Train Locks (`🔒`)
- **Station Rules**: Batch-constrain track ranges (e.g. `3,4` or `1-4`) as **Prefer**, **Only**, or **Forbid** by direction and train filter.
- **Single-Train Lock**: Double-click the track column or right-click a train in the right tree to lock its track; click **Re-solve Unlocked Trains** or **🔓 Clear Locks** anytime.

---

## 5. Writing Platforms Back to Original Timetables

1. **Close Excel first**. Write-back targets the original file, sheet, and row numbers; if you edited your Excel files after solving, reload and re-solve first.
2. Click **Write Platforms Back to Timetables** and review the file count, cell count, and conflict summary. Confirming overwrites Column E on stopping rows (skipping pass-throughs).
   - **Writing back with unresolved conflicts does not clear them**; if the same in-game line gets different platforms at the same stop across multiple sheets, Timetable Import will still reject it until unified or split into separate lines.
3. If a sheet is protected or target cells contain formulas/merged cells, fix the workbook and re-solve.
4. Timestamped `.bak` backups are created automatically next to each modified workbook. Spot-check Column E, then proceed to [Timetable Import & CSV](./07_timetable_import.md). See [Backup & Recovery](./12_recovery.md) if you need to roll back.
