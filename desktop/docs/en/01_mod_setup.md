# In-Game Companion Mod Guide

The desktop app cannot read game memory directly. All **trajectory recording, station yard scanning, station/line ID exporting, and in-game line/platform writes** are bridged via the companion mod **TPF Timetable Toolkit Companion Mod** (`tpf2_timetable_toolkit_1`) and the save's `.sav.lua` file.

> [!IMPORTANT]
> **Remember the In-Game vs. External Save Sync Mechanism:**  
> The save running in-game (memory) and the `.sav.lua` file on disk are **not** synced in real time:
> - **Save Game** syncs in-game state → external `.sav.lua`.
> - **Load Save** syncs external `.sav.lua` → in-game memory.
>
> Always know which side holds your latest changes to avoid data loss.  
> **Standard workflow**: Record in-game → **Save Game** → Import in desktop app → If you will keep playing and saving, **clear cache in-game**; if you are exiting or reloading, **clear cache in the desktop app**.

---

## 1. Installation & Load Order (Critical)

1. Search **`timetable toolkit`** on the Steam Workshop and subscribe (the GitHub `mod/` folder is a backup copy only — never enable both at once, and the legacy AutoFill Assist mod cannot replace this companion mod).
2. Enable the companion mod in your savegame's mod list.
3. **Move it to the very bottom of the mod load order**:
   - The built-in Power Standardization module must load after all rolling stock mods to override their acceleration/tractive parameters properly.
4. The companion mod handles data collection and line/platform updates; running trains on a schedule also requires enabling a compatible timetable mod. Load the save and save once to initialize.

---

## 2. Opening the In-Game Assistant

Once loaded, click **Timetable Assistant** on the bottom toolbar (UI language follows the game language):
- Idle: `Timetable Assistant`
- Recording: `Timetable Assistant [REC]` (green highlight)
- Pending line updates written by desktop: `Timetable Assistant [Pending:N]` (gold highlight)

Clicking it opens the **3-tab** assistant window.

---

## 3. Tab Reference

### Tab 1: Profiler & Yards

Collects the two core datasets for the desktop app: **vehicle running trajectories** and **railway station yard layouts**.

#### A. Recording Vehicle Trajectories (for Profiler & Door Animations)

1. Click **Refresh Lines** (toggle **Rail w/ Trains Only: ON** to filter out buses/empty lines).
2. Check one or more lines meeting both criteria:
   - Must be a **pure rail line**;
   - Must have **exactly 1 train** assigned (0 trains, multiple trains, or non-rail lines are highlighted in red and rejected to avoid mixing data).
3. Click **Start Recording** and let the train complete its target route at normal speed (a full round trip is recommended).
   - **Appending mid-recording**: Active lines lock in gray as `[REC]`. To add more single-train rail lines mid-batch, click **Refresh Lines** → check new lines → click **Append Recording**.
4. Click **Stop Recording** when finished (automatically refreshes map, station/line IDs, and `#` waypoints).
5. **Save the game** so data is written to `.sav.lua`, then switch to the desktop app to import.

> [!NOTE]
> This tab only records raw vehicle trajectory data. For detailed profiling logic, recording strategies, and verification rules, see [Ruler & Profiling](./04_profiler.md).

> [!IMPORTANT]
> **Vehicle Replacement Rules Mid-Recording:**
> - **Allowed**: Deleting the train on the line, or selling the old train and buying a new train to assign to the line (the new train gets a fresh entity ID, preserving the old trajectory cleanly).
> - **Forbidden**: Editing/replacing the consist of a currently recording train in-place (reuses the same entity ID, mixing two different vehicles' dynamics and door animations into one polluted record).

> [!TIP]
> **Recommended Workflow for Batch Door-Animation Measurement:**  
> Build a very short 2-station test line with no passenger demand, place all vehicles to be measured in a depot, start recording, and send them out one by one — selling each vehicle after it finishes before dispatching the next:
> 1. **Capture a complete cycle**: Ensure each train departs Station 1, arrives at Station 2, and opens its doors — wait until you **at least see the train reverse/turn around** before selling it.
> 2. **Collect in small batches**: Collect in the desktop app after every **2–3 vehicles**. In-game vehicle IDs/names can be messy, and recording too many at once makes them hard to tell apart.

#### B. Refreshing Station / Line IDs & `#` Waypoints

- Click **Refresh Station/Line IDs Now** to immediately export all railway stations, line stop sequences/platforms, and all `#`-prefixed track waypoints into the save cache without running a train.
- **Save the game** to sync to the desktop app.
- **Notes on adding `#` Waypoints (Junctions / Signal Boxes):**
  - Adding a new `#` waypoint along an existing single-path line splits the existing ruler segment cleanly in two without re-running trains.
  - **Branching caveat**: Do **not** record trains on both branches before setting up a waypoint at a junction — otherwise the shared trunk will not be merged automatically.
  - **Direction-specific speeds**: Passing speed limits at `#` waypoints are handled just like stations, calculating distinct passing times based on travel direction.
  - See [Ruler & Profiling](./04_profiler.md) for full details on waypoint merging and splitting.

#### C. Scanning All Railway Station Yards

1. Choose the **Throat Scan Radius** (default works for most stations; increase for very long major hub throats).
2. Click **Scan All Rail Yards**, wait ~1 second for the completion message, then **save the game**.
3. Switch to the desktop **Station Yard Layout** tab to import.

#### D. Bottom 4-Row Cache Status & Cleanup

The bottom panel displays live sizes and sync states for **Tracks / IDs / Yards / Pending Lines**.

> [!WARNING]
> **Why Clear Cache — and Where It Takes Effect:**  
> The game engine **deep-copies all script cache multiple times per second** during simulation. Large leftover track or yard caches directly cause in-game lag and stuttering, so clear them promptly once synced to the desktop app.  
> Per the in-game vs. external save mechanism above, what impacts your currently running game is the **in-game memory cache**, not the file on disk:
> - If you plan to **keep playing without reloading**, you must clear cache **inside the in-game assistant** (and save) for immediate relief;
> - Clearing from the desktop app only updates `.sav.lua` on disk and takes effect after reloading the save.

---

### Tab 2: Power Standardization

**Read-only** view of the active EMU and passenger locomotive power coefficients loaded in the current save.
- To modify values, edit and write them from the desktop **Power Standardization (Mod)** page, then **reload the save**.

---

### Tab 3: Line Import

Only needed when the desktop app has generated pending line creation, stop-order overwrite, or platform changes:

1. Reload the modified save; the bottom button highlights in gold as `Timetable Assistant [Pending:N]`.
2. Open this tab and click **Inspect Route** on each line to verify stop order and platform numbers.
3. Check the verified lines (or **Select All**), click **Import Selected Lines**, and confirm.
4. The mod safely creates/updates lines via official game commands. **Save the game** when done.

> [!NOTE]
> Brand-new lines only receive an official `lineId` after being confirmed here; return to the desktop app to refresh IDs and run the second timetable import pass. See [Timetable Import & CSV](./07_timetable_import.md).
