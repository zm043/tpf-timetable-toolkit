# Ruler & Global Corridors (Running Time Profiler)

This page is the **network and running-time modeling core** of the toolkit: converting 5Hz in-game benchmark trajectories into physical segments, speed-tiered rulers, and global corridors, then exporting accurate reference Excel sheets.

> [!WARNING]
> **Important Premise — Freight Trains:**  
> Freight train running times may vary depending on cargo load weight. The author currently has no practical experience scheduling freight timetables; if you frequently run freight schedules, feel free to contact the author to discuss potential targeted optimizations.

> [!IMPORTANT]
> **Remember the In-Game vs. External Save Sync Mechanism:**  
> The save loaded in-game (memory) and `.sav.lua` on disk are **not** synced in real time. Saving syncs in-game → disk; loading syncs disk → in-game. Always know which side holds your latest state.  
> **Standard workflow**: Record in-game → **Save Game** → Import in desktop app → If you will keep playing and saving, **clear cache in-game**; if you are exiting or reloading, **clear cache in the desktop app**.

---

## 1. Benchmark Recording Guidelines

1. **One Train Per Line**: Each recorded line must have **exactly 1 train**.
2. **Express + All-Stop Pair**:
   - **For arbitrary stop/pass combinations**: Record both a **non-stop express benchmark** (captures full speed envelope and through-station/waypoint throat curves) and an **all-stop run** (captures acceleration/braking penalties and station stops) for the same speed ruler;
   - **Single fixed stopping pattern**: If that speed tier only ever uses one fixed stopping pattern, recording that single pattern is sufficient.
3. **Separate Rulers by Speed Tier**: Rulers (e.g. `120`, `140`, `160`, `250`, `350`) are stored independently. Physical segment speed envelopes are shared, while per-ruler dynamics and access stay strictly separate.

> [!IMPORTANT]
> **Key Recording Best Practices (Read Carefully):**
> - **Avoid signal holds**: Keep the route clear during recording. If another train causes an abnormal slowdown, spot it in the desktop velocity review graph and **discard the dirty run** (or re-record with **Overwrite Mode**).
> - **Mid-recording vehicle changes**: **Allowed** to delete the train or sell it and buy a new train (fresh entity ID, cleanly separated); **forbidden** to modify/replace the consist in-place (reuses the same entity ID and pollutes the record).
> - **Record complete start-to-finish runs**: Start recording slightly early (e.g., before the train arrives at the origin station) so departure and arrival curves are complete.
> - **Run one benchmark probe first**: Run a single benchmark train first to check for unexpected speed-limit spots or wrong routing. If anything looks wrong, do not confirm/import the dirty data (see below).
> - **Small, frequent batches**: Avoid recording too many lines at once — small, frequent imports ensure that clearing a dirty batch never wastes large amounts of good recordings.
> - **Maintain `#` Waypoints BEFORE importing lines**:
>   - Always maintain and merge `#` waypoints first (via **Manage Waypoints**), then import lines.
>   - Adding a `#` waypoint along an existing single-path line splits the ruler cleanly in two — do **not** record trains on both branches of a fork before the waypoint is set up, or the shared trunk won't merge.
>   - Passing speed limits at `#` waypoints are handled direction-independently just like stations.
>   - For widely separated waypoints added later that require manual merging, you currently need to delete the affected segments and re-record (a future update will allow merge-before-split; up/down times for merged separated waypoints are still calculated independently). See `#` Waypoint rules below.

---

## 2. Importing & Reviewing Saves (Zero-Side-Effect Preview)

1. Stop recording and **save the game**, then click **Import / Review Save**.
2. In **Benchmark Data Review — Per-Train Velocity & Route Check**:
   - The top banner shows new/updated segments (and warns if a newly inserted station splits an existing direct segment).
   - The folded outbound/return velocity graph highlights:
     - **Red segments**: wide lateral divergence (`≥ 3` consecutive frames `> 8.5 m`, possible wrong track/routing);
     - **Orange segments**: overlapping outbound/return (`≥ 3` consecutive frames `< 1.5 m`, single-track or shared track);
     - Unexpected signal-induced decelerations.
   - **Canceling has 0 side effects**: Nothing is written to `.tpft` until you click **Confirm & Import All**.
   - **Discarding dirty data**: If you see wrong routing or red-signal holds, cancel the import and **clear the recording cache** to discard the bad run (another reason to record in small batches).

> [!WARNING]
> **Never hastily click Confirm on inaccurate data!**  
> Once confirmed, polluted data merges into `.tpft`; undoing requires rolling back via **History Snapshots** or manually deleting polluted segments one by one. Always inspect every curve carefully first.

> [!NOTE]
> - **Door Animation Inclusion**: Recorded runs include the recording vehicle's door animation duration; you can select or customize target vehicle door durations at export time.
> - **Switching Vehicle Models on the Same Ruler**: Running different rolling stock on the same ruler can introduce extra timing error due to differing power curves. Enable **Power Standardization** before recording if you want to eliminate this difference.

3. **When to Enable "Re-measure Overwrite Mode"**:
   - Whenever you **rebuilt track, removed slow curves, or downgraded a section's speed limit** (e.g. `160 → 120`), check **Re-measure Overwrite Mode** before confirming so old speed envelopes and throat curves on hit segments are cleared and rebuilt.
4. **Verification Thresholds**:
   - Click **Verification Thresholds** in the toolbar to tune overlap/divergence rules (default: `≤ 250 m` auto-merge as normal throat variance; `250–500 m` prompt for confirmation; `> 500 m` reject to prevent mixing wrong tracks).

---

## 3. Map Views, Color Scales & Co-Located Passenger/Freight Stations

### 1. Standard Speed Scale (4-Tier OpenRailwayMap Style)
- **Olive Yellow**: `< 120 km/h`
- **Bright Orange**: `120 – 200 km/h`
- **Bright Blue**: `200 – 300 km/h`
- **Red**: `≥ 300 km/h`

### 2. Cold-Color Status Map (Data Completeness Check)
Check **Show Active Ruler Status (Cold-Color View)** on the right panel:
- **Green** near a station: **both stopping and passing data are present**;
- **Solid Blue Circle / Solid Blue End**: **stopping** ruler data present;
- **Hollow Purple Ring / Dashed Purple End**: **non-stop passing** data only;
- **Light Gray**: no data yet for the active ruler.

### 3. `#` Waypoint (Junction) Rules & Automatic Lossless Splitting
- Only track waypoints starting with ASCII **`#`** are recognized; same-name up/down waypoints within `≤ 15 m` (`|dz| ≤ 5 m`) auto-merge into one logical node (displayed as a teal-gray diamond; pass-through only).
- **Lossless Split Conditions**: After clicking **Refresh Station/Line IDs** in-game and syncing, existing passing data is split losslessly (with 3D elevation check `|dz| ≤ 5.0 m`) **only when**:
  1. Physical tracks have not changed;
  2. Up/down waypoints are close enough to auto-merge;
  3. Only a single route passes through the segment.

### 4. Co-Located Passenger & Freight Station Disambiguation
- Passenger and freight stations in one game construction, such as `Suzhou West` and `Suzhou West Freight`, are recorded with the construction ID and station type. The desktop app uses that evidence to create a map group that can collapse or expand with zoom. Clicking a collapsed point still opens a picker for both station IDs.
- Stations in separate constructions, such as `Danyang` and `Danyang Freight Yard`, keep separate logical station and route IDs by default. If you want them shown as one hub on the map, link them manually in Station Management. The visual link does not change the station IDs used for route measurement.
- Station Management is available from this page even when Station Yard Structure has never been synchronized. A linked yard with no recorded route remains available on the map, and the picker shows its ID and no-route status.

> [!NOTE]
> **Difference from Station Yard Merging**: Station Management handles map display, click disambiguation, and route-measurement station selection. The Joint Scheduling option in Station Yard Layout puts independent yards into one throat-conflict model. These choices can be made separately.

---

## 4. Managing Rulers & Global Corridors

### 1. Ruler Management
- Switch, **Rename**, or **Merge** rulers in the right-hand panel.
- Use **Delete Segment** (removes physical track across all rulers) or **Delete Ruler Data** (removes active ruler's data on a segment only). Press `Esc` to exit delete mode.

### 2. Global Corridors (Required for Auto Platform Assignment)
1. Click **+ New Corridor** and enter a name (e.g. `Shanghai-Nanjing`).
2. Select stations and `#` waypoints in order and save.
   - **Multi-line parallel sections**: Carefully click in **`Station → Segment (Line) → Station`** order so you don't accidentally pick a parallel line.
3. The station list below shows inter-station runtimes (`[Pass]` for pass-through stops, `[Waypoint]` for `#` nodes).
   - **Displayed vs. Exported Time**: The corridor panel displays the **average of up/down times**, while actual exported reference sheets calculate **up and down directions separately**.

> [!IMPORTANT]
> **Linkage with Auto Platform Assignment**: If you plan to use **Auto Platform Assignment**, make sure all relevant Global Corridors are created here — corridor names are exported automatically in Column G of the reference sheet.

---

## 5. Exporting Reference Timetables (Closed-Loop Routes)

> [!IMPORTANT]
> **Closed-Loop Requirement**: Exported routes must start and end at the **same station** (forming a closed round-trip or loop).

1. Click **Export Train Timetable** in the toolbar to enter export mode.
2. Select the target ruler.
3. **Select Stations & Stopping Pattern**:
   - **Recommended — Select via Global Corridors**: Pick stations quickly along your defined corridors (even for cross-corridor or skip-stop trains, you can pick via corridor first and then click any station to toggle it to pass-through).
   - **Or click directly on the map**: Actively select the desired segment when parallel lines exist; skip non-stop stations by clicking **`Segment → Segment`**. Click any station to toggle **Stop (solid blue)** vs. **Pass (hollow purple)** (`#` waypoints are pass-only).
4. **Round-Trip & Asymmetric Turnaround Tools**:
   - **Identical outbound & return paths**: After selecting the outbound leg, click **Mirror Return & Close** to generate a symmetric return trip automatically.
   - **Different return path / asymmetric loop**: For example, outbound `Shanghai → via Line A → Nanjing` and return `Nanjing → via Line B → Shanghai`, click **Next Leg** after the first leg (locks the current leg and clears map highlights, continuing from the last station) to avoid overlapping clicks.
   - Review the full sequence in **Selected Route** on the right; **Undo Step** works across legs.
5. **Choose Door Animation & Generate XLSX**:
   - Click **Generate XLSX** and select either an existing preset from the **Door Animation Library** or **manual custom open/close durations**.
   - Up/down directions are computed separately (**Col F = `HH:mm:ss` runtime, Col G = Global Corridor**). Press `Esc` to exit. Next step: [Excel Authoring & File Format](./11_excel.md).

### Missing-Data Export Errors Quick Reference

| Missing Data | What to Check / Record |
| :--- | :--- |
| Real dynamics calibration | Re-import and verify raw trajectories for the target ruler |
| Physical segment missing | Verify tracks weren't deleted/rebuilt and the route is connected |
| Active ruler has no data | Switch to a measured speed tier; rulers don't borrow from each other |
| Departure / Arrival throat | Check the exact direction in the error (reverse direction cannot substitute) |
| Through-station pass | Record a non-stop run entering and exiting via the exact specified directions |

---

## 6. History Snapshots & Rollback

Click **History Snapshots** in the toolbar to restore any of up to 20 saved states (a pre-restore snapshot is always taken automatically). See [Backup & Recovery](./12_recovery.md) for Excel and savegame restoration.
