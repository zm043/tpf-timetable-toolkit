# Station Yard Layout

> [!NOTE]
> **When is this page needed?** If you only import timetables and don't use Auto Platform Assignment, you can skip this page completely. After your first scan, check three things: **whether platform counts match, whether throats connect to adjacent stations, and whether exit directions are accurate** — visually busy trackwork doesn't necessarily need cropping.

This page imports real in-game platforms, switches, and throat exits into your `.tpft` project so you can **crop unrelated branches, manage exit directions, and merge co-located passenger/freight hubs** for Auto Platform Assignment.

---

## 1. Importing & Smart Syncing Station Yards

1. In-game, open **Timetable Assistant → Profiler & Yards**, click **Scan All Rail Yards**, wait ~1 second for completion, and **save the game**.
2. Back on this page, click **Load Station Yards from Save (.sav.lua)**:
   - **First Import**: Imports all scanned railway station yards.
   - **Incremental Sync (Smart Mode, Recommended)**: Keeps unchanged stations intact, avoids re-adding already-merged sub-stations, and updates changed topologies while preserving your manual crops and exit settings whenever possible.
   - **Force Full Overwrite**: Only use when you want to discard all previous crops and merges and start fresh.
3. Click any station on the map or double-click it in the right list to open its **Station Throat Detail View**.

> [!NOTE]
> Only railway stations with real platform structures appear here (`#` waypoints have no platforms). Click **Sync Global Map** to align coordinates with the Profiler map.

---

## 2. Inspecting Throats & Lasso Cropping (`✂`)

Because in-game scanning captures everything within a fixed radius, large hubs may pick up nearby depots, connecting loops, or adjacent viaduct fragments:

1. In the detail view, toggle **Horizontal Align**, **Signals**, and **Exits** as needed.
   - Platform labels (e.g. `Platform 3`) match in-game platform numbers 1:1; track colors use the same 4-tier speed scale (with slate gray for `< 80 km/h` diverging switches).
2. Click **✂ Lasso Delete** and draw around unwanted tracks:
   - **Orphan Cascade Protection**: Automatically includes track fragments that would become disconnected from main platforms;
   - Click **Confirm Delete** (auto-saved), or **Reselect** / **Exit Lasso** (`Esc`).
3. **Undo & Restore**:
   - **↩ Undo** reverts the last crop;
   - **↺ Restore Original** reloads the raw scan from the linked save (if the save cache was already cleared, re-scan and save in-game).

---

## 3. Right Panel: Exit Management

Fine-tune auto-detected throat exits directly in the **Exit Management** panel:
- **Enable/Disable checkbox**: Disable depot leads or stub tracks so they aren't used for platform matching.
- **Double-click Exit Name**: Rename the adjacent station direction manually.
- **Direction (`Auto` / `In Only` / `Out Only`)**: Override automatic left/right-hand deduction on complex flyovers or one-way leads.

All edits **auto-save silently**.

---

## 4. Merging Co-Located Passenger & Freight Yards

When a passenger station and a freight terminal sit side-by-side sharing the same throat switches, they have separate `stationId`s in-game. Merging them lets Auto Platform Assignment detect cross-conflicts between passenger and freight trains in the shared throat:

### Manage the relationship before joint scheduling
- Station Management is available from the Running Time Profiler map and from this page. It can save map association, display mode, and the shared through-track fallback before any yard structure is synchronized.
- Passenger and freight stations in one game construction are linked automatically. Stations in separate constructions stay separate by default and can be linked manually when needed.
- A link controls map display and route-measurement station selection. Only the Joint Scheduling option and a synchronized yard structure place independent yards into one throat-conflict model.

1. Hold `Ctrl` to select both terminals in **Scanned Stations** on the right.
2. Click **Merge Station Views** (original individual yards stay safely backed up).
3. During solving, passenger and freight trains share throat conflict checking while strictly staying in their own platform pools (**never mixing passenger/freight platforms**).
4. Click **Split Merged Station** anytime to restore the original separate yards.

---

## 5. What to Redo After Rebuilding Tracks or Stations

| Change | Recommended Action |
| :--- | :--- |
| Only changed train arrival/departure times | No yard rescan needed — reload timetables and re-solve in Auto Platform Assignment |
| New station, added/removed platforms, or rebuilt switches | Refresh IDs, rescan yards, save in-game, then run **Incremental Sync** here and verify platform numbers & exit overrides |
| Long hub throat truncated before switches | Increase **Throat Scan Radius** in-game, rescan, and sync (renaming exits manually cannot add missing tracks) |
| Depot lead or spur stole an adjacent station's exit name | Disable the unrelated exit and fix the target exit name in **Exit Management** rather than deleting shared switches |

> [!TIP]
> **Keep platformless through mainlines**: Tracks running between platforms (e.g. the center two tracks of a 2-platform, 4-track station) are often express through tracks — don't crop them just because they lack platform numbers; assign them under [Mainline Check](./06_platform_scheduler.md).
