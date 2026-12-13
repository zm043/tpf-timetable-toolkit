# Station Yard Layout (Optional)

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

This module imports scanned in-game terminals, switches, and throat exits into your `.tpft` project, allowing you to **crop extraneous tracks, configure exit directions, and merge co-located passenger/cargo stations** for **Auto Platform Assignment**.

> [!NOTE]
> If you do not use **Auto Platform Assignment**, you can skip this entire page.

---

## 1. Importing & Smart Syncing Station Yards

1. In-game, open **Timetable Assistant → Profiling & Station Yards**, click **Scan All Rail Station Yards**, wait ~1 second, and **save the game**.
2. In the desktop app, click **Load Station Yards from Save (.sav.lua)**:
   - **Initial Import**: Imports all scanned rail station yards.
   - **Smart Incremental Sync (Recommended)**: Recognizes existing yards—unchanged stations are left untouched, already-merged stations do not re-add their sub-stations, and modified stations update while preserving your manual crops and exit overrides.
   - **Force Full Overwrite**: Use only if you want to discard all previous crops and merges and start fresh.
3. Click any station on the map or double-click the right-hand list to open its **Single-Station Throat View**.

---

## 2. Single-Station Throat View & Lasso Cropping

Because yard scanning captures all tracks within a fixed radius, large hubs may include nearby depot leads or unrelated elevated tracks. Use freehand lasso cropping to clean them up:

1. Toggle **Horizontal Align**, **Signals**, and **Exits** as needed.
   - Displayed terminal numbers (`Platform N`) match in-game rail terminal numbers **1:1**. Track colors follow the 4-tier speed palette (with slate gray for `< 80 km/h` diverging turnouts).
2. Click **✂ Lasso Erase**:
   - Drag around unwanted tracks to highlight them with animated dashed lines;
   - **Anti-Island Cascade**: Any track fragments disconnected from the station platforms by your crop are automatically included so no orphaned segments remain;
   - Click **Confirm Erase** (saved automatically), **Clear Selection**, or **Exit Lasso** (`Esc`).
3. **Undo & Restore**:
   - Click **↩ Undo** to revert the last crop;
   - Click **↺ Restore Original** to revert the station to its raw scanned snapshot.

---

## 3. Exit Management Panel

On the right side of the single-station view, use **Exit Management** to refine throat exits:

- **Enable/Disable Checkbox**: Uncheck depot leads or unfinished stub tracks to exclude them from platform routing.
- **Double-click Exit Name**: Rename the neighbor station label assigned to that exit.
- **Direction Override (`Auto` / `Arrival Only` / `Departure Only`)**:
  - `Auto` pairs tracks using measured trajectories and your left/right-hand running setting;
  - Manual overrides take highest priority for complex grade-separated flying junctions or one-way leads.

All changes are saved automatically.

---

## 4. Merging & Splitting Co-Located Passenger/Cargo Yards

When a passenger station and a cargo station share the same throat switches (e.g., `Suzhou West` and `Suzhou West Cargo`), they have separate in-game `stationId`s. Merging them ensures shared throat conflicts between passenger and cargo trains are solved together:

### Merge
1. In the overview list on the right, `Ctrl`-select the co-located passenger and cargo stations.
2. Click **Merge Yard Views**. The original sub-stations are archived safely and replaced by one combined yard.
3. During **Auto Platform Assignment**, passenger and cargo trains share the throat conflict matrix while remaining strictly isolated to their own passenger/cargo terminal pools.

### Split
- Select a merged station and click **Split Merged Yard** to restore the original independent stations.
