# Troubleshooting & FAQ

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

This toolkit follows a **zero silent fallback** policy: missing data, invalid formats, or routing conflicts are always reported explicitly. Below are the most common issues and fixes.

---

## 1. Savegame & Companion Mod Sync

### Q1: I finished recording or scanning in-game, but the desktop app doesn't see it {#faq-save-not-updated}
- **Cause**: *Transport Fever 2* does not update `.sav.lua` on disk while running.
- **Fix**: Click **Save Game** in-game first, then click **Import / Review Save** or **Refresh** on the desktop cache bar.

### Q2: I imported timetables in the desktop app, but nothing changed in-game {#faq-game-not-reload}
- **Cause**: The game does not hot-reload `.sav.lua` while running.
- **Fix**: **Reload the save** in-game. If you added/overwrote lines or changed Column 5 terminals, also open **`Timetable Assistant [Pending:N]` → Line Import** to confirm and apply those line changes.

### Q3: The cache bar shows "Unsynced", but the review dialog shows 0 curves {#faq-unsynced-empty}
- **Cause**: A recorded train did not complete a full station-to-station leg before stopping recording.
- **Fix**: Confirm the review dialog to stamp it as synced, or click **Clear Trajectories** on the cache bar.

### Q4: In-game frame rate drops during long play sessions {#faq-game-lag}
- **Cause**: Large trajectory or yard scan caches left in **in-game memory** are deep-copied between simulation and GUI threads on every tick.
- **Fix**: Once the desktop cache bar shows green (synced to `.tpft`):
  - If you plan to reload the save: click **Clear Trajectories** / **Clear Yards** on the desktop cache bar;
  - If you plan to keep playing without reloading: clear them from the bottom of the in-game **Timetable Assistant** window and save your game.

---

## 2. Ruler & Profiling / `#` Waypoints

### Q5: Review dialog says "No complete station-to-station run curve detected" {#faq-no-complete-curve}
- **Cause**: The train did not complete a full run between two rail stations, or station IDs were not refreshed after building new stations.
- **Fix**: Let the single-train benchmark run across at least two consecutive rail stations before stopping recording and saving.

### Q6: A newly built `#` waypoint doesn't appear on the desktop map {#faq-waypoint-missing}
- **Check 3 things**:
  1. The waypoint name starts with ASCII **`#`** (e.g., `#JunctionA`);
  2. Click **Refresh Station/Line IDs Now** in-game and **Save Game** (no line needs to pass through it);
  3. Click **Import / Review Save** in **Ruler & Profiling**—if it lies along an existing segment within `|dz| ≤ 5.0 m`, the segment splits losslessly and shows a teal-gray diamond.

### Q7: Will a `#` waypoint on an elevated viaduct split a ground track directly below it? {#faq-waypoint-elevation}
- **No**. Splitting, pass detection, and same-name merging all enforce 3D elevation checks (`|dz| ≤ 5.0 m`).

### Q8: Track speed limit didn't decrease after realigning or downgrading a line {#faq-speed-not-dropped}
- **Cause**: Normal incremental imports merge speed envelopes conservatively.
- **Fix**: Re-record the affected section and check **Retest Overwrite Mode** in the Benchmark Review dialog before confirming.

---

## 3. Auto Platform Assignment

### Q9: Error "Column 6 corridor validation failed / missing corridor" {#faq-col6-missing}
- **Cause**: Auto Platform Assignment requires every arrival row (Row 2 onward) to specify an existing **Global Corridor** name in Column 6.
- **Fix**: Verify the corridor exists in **Ruler & Profiling → Global Corridors** and matches Column 6 spelling exactly (or skip Auto Platform Assignment if you don't need it).

### Q10: Error "Cannot find adjacent stations A and B in corridor" or station turns red {#faq-adjacent-not-found}
- **Checklist**:
  1. Ensure both stations are imported in **Station Yard Layout** (and co-located passenger/cargo stations are merged);
  2. If a `#` waypoint sits between them, include it in the corresponding Global Corridor;
  3. Open the station's **Exit Management** panel and verify the exit toward the neighbor station is enabled and properly named.

### Q11: Curved throat misses mainline, branch triggers false crossing, or custom track rules needed {#faq-curved-throat}
- **Fix**:
  1. Click **Review Pending Stations**, double-click the station, and open **Mainline Inspection**:
     - On **Mainline Detection**, correct misidentified through mainlines or set non-through branch directions to **No Through Mainline**;
     - On **Pass-Through Settings**, fix through paths (including non-platform `I / II` tracks) via **Station-Wide** or **By Movement** mode;
  2. For stopping train preferences, add **Station Rules (`⚙`)** or double-click a train's track cell to lock it (`🔒`).

---

## 4. Timetable Import & Batch CSV Export

### Q12: Error "Platform number must be a positive integer" {#faq-col5-invalid}
- **Cause**: Column 5 accepts only **positive integers (`1, 2, 3…`)** or blank cells (text like `"P1"`, `0`, decimals, or conflicting numbers for the same stop across sheets are rejected).
- **Fix**: Use pure positive integers or leave Column 5 blank for default game assignment.

### Q13: Batch CSV Export flags "Sheet name is not a valid filename" {#faq-csv-invalid-sheet}
- **Cause**: The sheet name contains invalid filesystem characters (`/ \ : * ? " < > |`), leading/trailing spaces, trailing periods, Windows reserved device names (`CON`, `AUX`, etc.), or collides with another sheet name across workbooks.
- **Fix**: Rename the flagged Excel sheet(s) and click **Scan Preview** again.
