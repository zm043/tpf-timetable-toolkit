# Auto Platform Assignment (Optional)

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

This **optional module** combines real switch topology from **Station Yard Layout**, **Global Corridors** from **Ruler & Profiling**, and your Excel timetables to solve conflict-free terminal and throat route assignments, complete with **120 FPS dynamic throat playback**, **Mainline Inspection**, and **Station Rules / Manual Locks**.

> [!NOTE]
> If you prefer assigning terminals manually or letting the game assign default terminals, you can **skip both Station Yard Layout and this page** and go straight to **Timetable Import** (Column 6 may remain blank).

---

## 1. Prerequisites

All three prerequisites are strictly validated (missing data is reported explicitly rather than guessed):

1. **Global Corridors Defined**: Trunk corridors (e.g., `Huning Line`) exist in **Ruler & Profiling**.
2. **Station Yards Imported**: Target stations are imported in **Station Yard Layout** (merge co-located passenger/cargo stations that share a throat first).
3. **`*_list.xlsx` Configured with Column 6 Filled**:
   - Root folder and `<save name>_list.xlsx` are configured in **Timetable Import**;
   - Every arrival row (Row 2 onward) in each timetable sheet has **Column 6** set to an existing **Global Corridor** name from **Ruler & Profiling** (blank cells are not allowed when running Auto Platform Assignment).

---

## 2. Level 1: Map Overview & Parameters

### 1. Timing Parameters & Built-In Safeguards
| Parameter | Default | Description |
| :--- | :---: | :--- |
| **Running Side** | `Left-Hand` | Determines default arrival/departure tracks on double-track exits; switch to `Right-Hand` for European/US saves |
| **Throat Occupancy** | `40 s` | Duration a normal arrival or departure locks throat switches |
| **Pass-Through Departure** | `25 s` | Throat occupancy specifically for **pass-through departures**; **pass-through arrivals always retain full throat protection (default 40 s)** to prevent signal slowdowns |
| **Platform Headway** | `40 s` | Minimum target gap between departure and next arrival on the same platform (hard floor `min(headway, 15 s)`) |
| **Throat Margin** | `Enabled · 5 s` | Extra safety buffer added to throat occupancy |

> [!TIP]
> **Physical Verification Behavior**
> - **3D Grade Separation**: Geometric track crossings with vertical clearance `> 5 m` are cleared as grade-separated; shared nodes/edges always conflict.
> - **3600 s Cyclic Checking**: Wraps cleanly across hour boundaries and detects pass-through events overlapping dwell windows.
> - **Elastic Compression**: When conflicts occur, the solver first drops margin, then steps throat occupancy down by `-5 s` (default floor `25 s`) and reports all compressions clearly; **pass-through arrival protection is never compressed**.
> - **Pass-Through Priority**: Non-stop pass-through trains lock their through paths before stopping trains are placed and never yield to stopping trains. Normal stopping trains support same-side reversals (zero-dwell pass-throughs cannot reverse).

### 2. Solving All Stations & Pending Review List
- Click **Solve All Stations** (`#` waypoints are skipped automatically).
- Map station colors indicate status:
  - **Green**: 0 conflicts and no review required;
  - **Yellow**: Solved with elastic compression or pending layout review;
  - **Red**: Unresolved physical conflict or missing-data error.
- Click **Review Pending Stations** to inspect all stations with **runtime conflicts, missing data, or layout review notices**; double-click any row to open its detail view.

---

## 3. Level 2: Single-Station Throat Playback

1. **Center Throat Canvas**: Real-time animation of arrivals, dwells, departures, and continuous pass-through movements; conflicts highlight in **pure red**.
   - **Track Numbering**: Passenger/cargo platforms use Arabic numerals matching in-game terminals 1:1; **non-platform through tracks** display as Roman numerals **`I / II / III / IV`**.
2. **Bottom Timeline Bar**:
   - Displays arrival, departure, and continuous pass-through event blocks (click to jump directly to that timestamp); **red is reserved exclusively for conflict alerts**.
   - Shortcuts: **`Space`** play/pause, **`←` / `→`** step.
3. **Right Train Tree**: Chronological list of arrivals, departures, and pass-through (`⇄`) movements with assigned tracks.

---

## 4. Manual Overrides: Mainline Inspection, Station Rules & Locks

Most stations solve automatically with zero manual setup. For complex curved throats, dead-end branches, or custom operating preferences, use these persisted tools (auto-saved to `.tpft`):

### 1. Mainline Inspection Editor (Mainline Detection + Pass-Through Settings)
Click **Mainline Inspection** in the single-station view (the second tab hides automatically when the station has no pass-through traffic or saved pass-through rules):

- **Tab 1: Mainline Detection**
  - Grouped by physical direction; the canvas draws **green solid lines for arrival, blue dashed lines for departure, and red dots for static crossing points**.
  - **Leave on Auto by default**; override only when a through mainline is misidentified (select a direction row, then double-click a track or pick from the dropdown).
  - **No Through Mainline**: Use for non-through branch lines; clears mainline tags and static crossing penalties for that direction while keeping full physical reachability, reversals, pass-through rules, and conflict checks intact.
  - **Key Tip**: For non-through directions, Tab 1 has little impact (leave on Auto or select **No Through Mainline**); **focus manual configuration on Tab 2 (Pass-Through Settings)**.
- **Tab 2: Pass-Through Settings** (three mutually exclusive modes; inactive settings are preserved when switching):
  1. **Auto**: Read-only display of automatically selected through paths;
  2. **Station-Wide**: Fix left→right and/or right→left pass-through tracks across the station (lists only active sides; candidates are the reachable intersection for that side);
  3. **By Movement**: Override specific physical arrival/departure segment pairs while leaving all others automatic.
  - Dedicated non-platform through tracks (`I / II`) can be assigned directly here without duplicating them on Tab 1.
- **Live Re-Solve & Confirmation**: Valid edits auto-solve and save immediately (unreachable or incomplete edits are not saved). Use **Revert to Opened**, **Reset All to Auto** (clears mainline/pass-through overrides while keeping station rules and single-train locks), or **Confirm Changes** to dismiss layout-review notices.

### 2. Station Rules (`⚙`) & Single-Train Locks (`🔒`)
- **Station Rules**: Filter by arrival/departure direction and train pattern to apply **Prefer**, **Restrict To**, or **Forbid** rules on track lists/ranges (e.g., `3,4` or `1-4`).
- **Single-Train Lock (`🔒`)**: Double-click a train's track cell or right-click in the train tree to assign and lock its track. The solver immediately re-checks conflicts using the same routing engine, and you can choose **Re-Solve Remaining Trains** around your locks or click **Clear Locks** (`🔓`).
