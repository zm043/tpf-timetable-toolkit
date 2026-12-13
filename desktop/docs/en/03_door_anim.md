# Door Animation Library

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

## 1. Why Door Animation Duration Matters

In *Transport Fever 2*, timetable dwell timing does not start the instant wheels stop, nor does a train depart the instant doors begin closing: after stopping, the train plays its door-open animation, waits for passengers or timetable departure time, and plays its door-close animation before accelerating.

Without accounting for each vehicle's actual door open/close duration, point-to-point timetable estimates accumulate **10–20 seconds of systematic error per stop**. This library stores measured door timings per train type and applies them automatically when exporting reference timetables.

---

## 2. Collection Methods & Clean-Stop Filtering

No manual stopwatch measurement is required. Use either method below:

### Method A: Auto-Collect from Existing Save & Rulers
1. Record normal benchmark runs in-game and save your game (passenger boarding along the route is fine).
2. Click **Collect Vehicle Animations (Save + Project Rulers)**:
   - Scans both `.sav.lua` trajectory caches and existing `.tpft` rulers;
   - **Clean-Stop Filtering**: The companion mod flags stops where passenger/cargo counts change or timetable holds occur. Dirty stops skip door-open sampling (door-close is still recorded), and repeated runs keep the shortest clean door-open duration so boarding delays never inflate animation times.
3. Collected entries are deduplicated automatically.

### Method B: Dedicated Short Test Line (Recommended for Many Train Types)
If your save uses many vehicle types or you want to collect door times for trains that will not run long benchmark routes, build a **short 2-station shuttle line** in an empty corner of the map with no passenger demand:
1. Run each train type on the short line for one round trip (keep 1 train per line while recording) and save the game.
2. Click **Collect Vehicle Animations (Save + Project Rulers)** in the desktop app to capture clean, interference-free timings for every train type at once.

---

## 3. Renaming & Manual Adjustments

- **Double-click Display Name**: Rename verbose internal consist strings into concise names (e.g., `CR400AF`, `25K Express`). The original internal name is retained in the background for deduplication, so re-collecting will never create duplicates or overwrite your manual edits.
- **Double-click Duration Cells**: Fine-tune open/close durations manually.
- **+ Add Manually / Delete Selected**: Pre-enter known timings or remove obsolete entries.

---

## 4. Integration

- Importing new benchmark runs in **Ruler & Profiling** automatically updates available entries here.
- Selecting a train type when exporting a reference XLSX in **Ruler & Profiling** automatically applies its stored door offset.
