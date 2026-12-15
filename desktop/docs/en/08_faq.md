# Troubleshooting & FAQ

This page organizes common questions by symptom and module for quick lookup.

- Getting started or choosing a usage mode: [Quick Start](./00_quickstart.md) → [Project & Save Management](./09_project.md).
- Checking Excel columns & formulas: [Excel Authoring & File Format](./11_excel.md).
- Reverting mistakes: [Backup & Recovery](./12_recovery.md).
- Confused by terms like "Game Line" vs. "Global Corridor": [Glossary](./13_glossary.md).

---

## 1. Installation, Versions & Save Sync

### Q1: Does this toolkit support Transport Fever 3? Does it include auto-scheduling or a train diagram editor?
- **Transport Fever 3**: Support is currently in development. For TPF3 timetable import right now, please temporarily use the standalone [`tpf2_autofill`](https://github.com/zm0423/tpf2_autofill) tool.
- **Auto-Scheduling / Diagramming**: This toolkit does **not** auto-generate timetables or draw stringline diagrams. Author schedules in external software (the author uses [qETRC](https://github.com/CDK6182CHR/qETRC), and a built-in CSV batch converter is provided).

### Q2: Why is the "Timetable Assistant" button missing in-game?
1. Subscribe to the companion mod on Steam Workshop by searching **`timetable toolkit`** (the GitHub `mod/` folder is backup only — never enable both; the legacy AutoFill Assist mod cannot replace it).
2. Enable it on your target save and move it to the **very bottom** of the mod load order (below all rolling stock mods).
3. Reload the save. Running trains on a schedule also requires a compatible timetable mod.

### Q3: Why can't the desktop app see newly recorded tracks or scanned yards?
In-game memory and `.sav.lua` on disk are **not** synced in real time. **Save the game** first, then click the import button on the corresponding desktop page (the top **Refresh** button only inspects disk state). Make sure the project points to the exact `.sav.lua` you just saved.

### Q4: Why didn't my imported timetables show up in-game?
The game does not hot-reload `.sav.lua`. Return to the main menu and **reload the modified save**. If lines or platforms were created/updated, also open **`Timetable Assistant [Pending:N]` → Line Import**, confirm **Import Selected Lines**, and save.

### Q5: The game is lagging after recording/scanning — where should I clear cache?
The game engine **deep-copies all script cache multiple times per second**, so leftover track/yard data slows down FPS. Once the desktop top bar capsules turn green (synced to `.tpft`):
- **Continuing to play without reloading**: Clear cache **inside the in-game assistant** and save to immediately free in-game memory;
- **Exiting or reloading the save**: Clear cache from the **desktop top bar**.

### Q6: Why does the app ask for `.sav.lua` instead of `.sav`?
`.sav` is the binary save, while `.sav.lua` is its paired system-level script companion file used for mod data and timetables. Select `.sav.lua` only — never edit it manually.

### Q7: Why won't "Pending Lines" disappear?
Pending lines await in-game execution through the game's official line API. Reload the save, open **Timetable Assistant → Line Import**, inspect the routes, click **Import Selected Lines**, and save.

---

## 2. Recording, Rulers, Waypoints & Rolling Stock

### Q8: Why does recording fail to start, or review shows 0 complete curves?
- **Start rejected**: Every recorded line must be a pure rail line with **exactly 1 train** assigned.
- **0 curves**: Recording was too short (didn't complete a full station-to-station leg) or new station IDs haven't been refreshed yet. Start recording before the train reaches the origin station and run a full round trip.

### Q9: What do red/orange curves mean, and what if a train hit a red signal?
- **Red**: Wide outbound/return divergence (possible wrong track); **Orange**: Overlapping outbound/return (single-track or shared track).
- For **dirty runs** (wrong track or signal holds), **cancel the import** and clear the recording cache to discard them — **never hastily click Confirm** (undoing afterward requires History Snapshots or manual segment deletion). Recording in small, frequent batches avoids losing good runs when discarding dirty ones.

### Q10: I downgraded a 160 km/h section to 120 km/h — why didn't the ruler speed drop?
Normal incremental imports preserve historical higher speed envelopes. Re-record the affected section and check **Re-measure Overwrite Mode** before confirming; delete completely obsolete segments with **Delete Segment**.

### Q11: Why isn't my new `#` waypoint showing up, or why won't far-apart waypoints auto-split?
1. Name it with a leading ASCII **`#`**, click **Refresh Station/Line IDs Now** in-game, save, and sync on desktop.
2. 3D elevation checking (`|dz| ≤ 5.0 m`) prevents viaduct waypoints from splitting ground tracks underneath.
3. **Lossless auto-split** only applies when tracks haven't changed, up/down waypoints are close enough to auto-merge, and only one route passes through. For widely separated waypoints added later that need manual merging, currently you must delete the affected segments, merge via **Manage Waypoints**, and re-record (merge-before-split is planned for a future update).

### Q12: The ruler has data, so why does exporting a timetable still say data is missing?
Export checks exact directional dynamics, departure/arrival throats, and through-pass records (reverse runs cannot substitute, nor can two unrelated through-runs be stitched at a junction). Record the exact missing direction shown in the error dialog.

### Q13: Why are there still small timing deviations in-game? What about freight trains?
Throat speed-limit variations across switches, signal placement, and freight train weight variations depending on cargo load can introduce minor deviations — always leave margin in dwell times. The author lacks freight scheduling experience and welcomes feedback from freight players.

### Q14: Door Animation Library didn't capture a vehicle, or I can't tell vehicles apart?
Capture requires a clean **Station 1 departure → Station 2 stop & door open → door close & departure** without boarding or timetable holds. Use a short 2-station no-demand test line:
1. Wait until you **at least see the train reverse at Station 2** before selling it;
2. Collect and rename after every **2–3 vehicles** so messy internal vehicle IDs don't pile up.

### Q15: Power Standardization didn't take effect, or old rulers didn't change?
1. Ensure you clicked **Write Mod Config** to the active mod folder, placed the companion mod at the **bottom** of the load order, and **reloaded the save** (verify in **Timetable Assistant → Power Standardization**).
2. **Order matters**: Power Standardization does not recalculate previously recorded rulers — enable and reload *before* recording (or re-record with Overwrite Mode).

---

## 3. Station Yards & Auto Platform Assignment

### Q16: Scanned yards don't appear on desktop, or do I need to rescan after rebuilding?
- After clicking **Scan All Rail Yards** in-game, wait for completion, **save the game**, and click **Load Station Yards from Save** on desktop.
- Timetable-only changes don't require rescanning; track/platform/switch rebuilds should be rescanned and imported via **Incremental Sync**.

### Q17: Solver says "Adjacent stations A and B not found on Global Corridor", or a station turns red?
Check in order:
1. Both A and B are imported in **Station Yard Layout** (merge co-located passenger/freight hubs if they share throats);
2. Any `#` waypoint between them is included in the **Global Corridor**;
3. Target exits aren't disabled or hijacked by a spur in **Exit Management**;
4. Column 6 (F) in the timetable sheet matches the Global Corridor name verbatim.

### Q18: Does Auto Platform Assignment check mainline rear-end or single-track conflicts?
**No.** It only solves **station platform allocation and throat routing conflicts**. Check and resolve timetable-level mainline conflicts in your external diagramming tool.

### Q19: Why didn't passing trains use platformless `I / II` mainlines, or curved throats misidentified?
Open **Mainline Check** inside the station view:
- Check **No Through Mainline** on Tab 1 for non-through branch directions;
- Use Tab 2 (**Pass-Through Settings**) to fix station-wide or per-direction through tracks (including platformless `I / II`).
- Use **Station Rules (`⚙`)** or single-train locks (`🔒`) for stopping trains.

### Q20: Platform write-back failed due to protected sheet, formulas, or merged cells?
Close Excel, unprotect the sheet, remove formulas/merges on target Column E cells, then reload timetables, re-solve, and write back. Timestamped `.bak` files are created automatically.

---

## 4. Excel, Timetable Import & CSV Conversion

### Q21: Why didn't "Import Stations / Lines" read my bus or truck stations?
This toolkit is built for rail timetables and **only reads railway stations**, automatically ignoring road, ship, and air stops.

### Q22: Why was Row 1 treated as data, or `05:30` became minute 30 in-game?
- **Train timetable sheets** start reading directly on **Row 1** (no header row); only `*_list.xlsx` starts on Row 2.
- Plain text `05:30` is parsed as **5 hours 30 minutes** (minute 30:00 in TPF2); write **`00:05:30`** for 5m 30s.
- Whether the last row repeats the origin station depends on whether **Ignore Last Row** is enabled.

### Q23: Why did a newly added line have no timetable after Pass 1? Is Column 5 required?
- **Two-pass rule**: The game cannot write timetables to a line that doesn't exist yet (no engine `lineId`). Run Pass 1 → reload & confirm line creation in-game → **save** → refresh lookup tables & run Pass 2 on desktop → reload save.
- **Column 5 may stay blank**: Even when adding or overwriting lines, leaving Column 5 empty simply uses the game's default platform assignment. If filled, positive integers only (`1, 2, 3...`).

### Q24: Why does Timetable Import read all runs, while Auto Platform Assignment misses some?
- When the sheet name is blank in `*_list.xlsx`, Timetable Import expands all sheets while Auto Platform Assignment reads only the first sheet (and requires XLSX with no space-separated multi-sheet cells).
- **Best practice**: Use XLSX, one run per uniquely named sheet without spaces, and list every `(File, Sheet)` pair explicitly.

### Q25: Which clear mode should I choose? Why did close trips get merged?
- **Overwrite Only (Default)**: Replaces timetables only for lines in this import (per-line replacement, so include all trips for any updated line).
- **Clear `_line` then Import**: Clears timetables for all lines listed in `_line.xlsx` first (trim `_line.xlsx` to control scope).
- **Clear All then Import**: Clears every line's timetable in the save first — review carefully.
- Trips on the same line differing by **≤ 5 seconds** at every stop trigger an automatic duplicate-merge prompt.

### Q26: CSV Batch Conversion reports invalid filenames or garbled Chinese in Excel?
- Sheet names cannot contain `/ \ : * ? " < > |`, leading/trailing spaces, trailing dots, Windows reserved names, or cross-workbook duplicates.
- Check **Write UTF-8 BOM** if double-clicking CSVs directly in Windows Excel shows garbled characters.

---

## 5. Rollback & Recovery

### Q27: How do I undo deleted segments, confirmed dirty data, or a bad save write?
- **Project (`.tpft`)**: Use **Ruler & Profiling → History Snapshots** (up to 20 rolling snapshots).
- **Excel**: Restore from the timestamped `.bak` copy next to the workbook.
- **Game Save (`.sav.lua`)**: If the game wasn't saved again, copy the `.lua.backup` in the Steam save folder back to `<SaveName>.sav.lua`; if new lines were already confirmed and saved in-game, load your full pre-import save backup. See [Backup & Recovery](./12_recovery.md).
- **Cleared Caches**: Data already synced to `.tpft` (green capsule) is unaffected.

Still stuck? Open an issue on [GitHub Issues](https://github.com/zm043/tpf-timetable-toolkit/issues) with your app version, current page, exact error text, and reproduction steps.
