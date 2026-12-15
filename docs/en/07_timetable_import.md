# Timetable Import & Batch CSV Conversion

This module batch-writes authored Excel / CSV timetables into your **Transport Fever 2** save (`.sav.lua`) and can also create or update in-game railway lines and platform assignments. To batch-export multiple Excel sheets into UTF-8 CSV files (e.g. for qETRC), use the **CSV Batch Conversion** tab on the left.

> [!IMPORTANT]
> **Key Differences from the Standalone Legacy Tool (`tpf2_autofill`):**
> 1. **Different Companion Mod**: Uses **TPF Timetable Toolkit Companion Mod** (Steam Workshop search **`timetable toolkit`**) instead of the legacy AutoFill Assist mod. A compatible in-game timetable mod is still required.
> 2. **Railway Stations Only**: Station import **only reads in-game railway stations**, ignoring bus, tram, truck, ship, and airport stops.
> 3. **Simple Mode Removed**: Legacy Simple Mode has been removed in this version; only `<SaveName>_list.xlsx` List Match Mode is used. See [Excel Authoring & File Format](./11_excel.md) for table structure and file naming.
> 4. **New Features & Standalone Update**: Adds **Skip Zero-Dwell Stops** (pass-through stations) and **creating/overwriting in-game lines and platforms**. Aside from line import, the other new features and optimizations here will also be brought to the lightweight standalone tool [`tpf2_autofill`](https://github.com/zm0423/tpf2_autofill) soon.
> 5. **Transport Fever 3 Note**: This toolkit currently supports Transport Fever 2 only; if you need Transport Fever 3 timetable import, please temporarily use the standalone [`tpf2_autofill`](https://github.com/zm0423/tpf2_autofill) tool.

---

## 1. Quick Workflow

1. **In-Game Prep**: Enable the companion mod (bottom of load order) and a compatible timetable mod, click **Refresh Station/Line IDs Now** in the in-game assistant, and **save the game**. Close the game or return to the main menu before writing from desktop.
2. **Select Working Folder & Save**: Choose your timetable working directory and target `.sav.lua` (see [Project & Save Management](./09_project.md) for save paths), and verify the **Compatibility Version**.
3. **Import Station & Line Lookups**: Click **Import Stations / Lines...** to generate or update `_station.xlsx` and `_line.xlsx` (no need to re-import unless stations/lines changed in-game).
4. **Prepare List & Timetables**: Maintain `<SaveName>_list.xlsx` (click **Generate List Template** if needed) and your timetable sheets per [Excel Authoring & File Format](./11_excel.md).
5. **Configure Options & Run**: Choose the clear mode, general options, and line-write permissions, click **Validate & Import Timetables**, review the summary dialog, and confirm.
6. **Reload Save In-Game**: Load the save in-game to apply changes (if lines/platforms were created or updated, confirm them in the in-game assistant as described below). Every write creates an automatic `.sav.lua` backup — see [Backup & Recovery](./12_recovery.md).

---

## 2. Station & Line Lookup Data

Click **Import Stations / Lines...** to import railway station and line name/ID tables:

- **Import Mode**: Choose **Overwrite** (recommended for cleaner sorting) or **Add Only**. This updates local lookup files only and is separate from timetable clear modes below.
- **Line Name Truncation**: Optionally truncate long in-game line names (e.g. `"G1/2 Shanghai-Beijing"` → `"G1"` using `/`) for easier matching.
- **Reviewing Lookup Files**: Generates `<SaveName>_station.xlsx` and `<SaveName>_line.xlsx`. You may edit names for matching as long as the game IDs remain accurate. Trimming `_line.xlsx` also controls which lines are cleared by **Clear `_line` then Import**.

> [!IMPORTANT]
> **Exact Name Matching Required:**  
> Station and line names used in your timetables and list file must **exactly match** the lookup tables (leading/trailing spaces allowed) and map to unique, valid game IDs. Any station or line name actually referenced by your timetables must be **unique** (unused stations/lines may share duplicate names). After adding, removing, or renaming stations/lines in-game, refresh IDs, save, and re-import here.

---

## 3. Import Options

### 1. Timetable Clear Scope (Overwrite Mode)

| Option | Scope & Behavior |
| :--- | :--- |
| **Overwrite Only (Default)** | Replaces timetables only for lines included in this import; all other lines keep their existing schedules. Note: replacement is per-line, so include all trips for any line you update. |
| **Clear `_line` then Import** | Clears existing timetables for all lines listed in `_line.xlsx`, then imports new data. Useful for selectively clearing only a maintained subset of lines. |
| **Clear All then Import** | **Clears existing timetables for every line in the save**, then imports new data (highest risk — review carefully). |

> [!WARNING]
> **Verify the clear scope before importing.** Clearing removes **timetable data** only — in-game lines themselves are not deleted.

### 2. General Options & New Features

| Option | Description |
| :--- | :--- |
| **xlsx / csv** | Source file format. CSV requires **UTF-8 encoding** and ignores sheet name columns in `*_list.xlsx`. |
| **Ignore Last Row** | Skips the final row of each timetable sheet (handy for skipping closing return-loop or summary rows). |
| **Timetable Stacking** | Splits repeating stop cycles inside a single sheet into separate timetable groups (not needed when each run is on its own sheet). |
| **Skip Zero-Dwell Stops** | **New**: Filters out pass-through rows where Arrival == Departure (applied after Ignore Last Row). |
| **Allow Adding Lines** | **New**: Allows queueing brand-new lines listed in `*_list.xlsx` for creation in-game (verifies all stops exist with unique names). |
| **Allow Overwriting Existing Lines** | **New**: Allows queueing updates when stop order or Column 5 platform numbers differ from the existing in-game line. |

- **Duplicate Timetable Auto-Merge**: If identical trips or trips whose arrival/departure times at every stop differ by **≤ 5 seconds** are detected on the same line, the app prompts to merge duplicates automatically.

### 3. Compatibility Version (TPF2 Timetable Mod)

Select the key format matching your installed timetable mod:
- **Timetable & Graph / Timetable 1.2**: String keys for line IDs;
- **Timetable 1.3–1.5**: Numeric keys for line IDs.

> [!WARNING]
> **The compatibility version must match your installed timetable mod**, or the game will fail to load timetables. Existing recognized entries are migrated to the selected key format on write.

---

## 4. Validation, Review & In-Game Line Import

1. Click **Validate & Import Timetables**.
2. Any operation creating lines, overwriting stop sequences, or changing Column 5 platforms opens the **Confirm In-Game Changes & Timetables** review dialog before writing `.sav.lua`.
3. **Reload the save in-game**:
   - Time-only updates on existing lines take effect immediately upon loading;
   - Line overwrites or platform changes appear in **`Timetable Assistant [Pending:N]` → Line Import** — inspect, click **Import Selected Lines**, and **save the game**.

> [!IMPORTANT]
> **Two Core Rules for Line Import (Read Carefully):**
> 1. **Column 5 (Platform Number) Can Still Be Left Blank**: Even when **Allow Adding Lines** or **Allow Overwriting Existing Lines** is enabled, Column 5 may remain empty — in that case, the game's default platform assignment is used.
> 2. **New Lines Require Two Passes (Create Line → Save → Second Import → Reload)**: Because the game cannot attach timetables to a line that does not yet exist (timetables must reference an engine-assigned integer `lineId`), any **newly created line** requires two passes:
>    - **Pass 1 (Create Lines)**: Import from desktop → reload save in-game → confirm under **Timetable Assistant → Line Import** (engine creates the line, assigns `lineId`, and mod refreshes IDs) → **save the game**;
>    - **Pass 2 (Write Timetables)**: Refresh **Import Stations / Lines...** on desktop → run **Validate & Import Timetables** again → **reload the save** in-game so both the new line and its timetables take effect.
>
> *(Existing lines with stop-order or platform changes already have a `lineId`, so Pass 1 writes their timetables simultaneously — no Pass 2 required.)*

---

## 5. Batch CSV Conversion (for qETRC & External Tools)

Switch to **CSV Batch Conversion** on the left to batch-export all Excel sheets referenced in `*_list.xlsx` to UTF-8 CSV (does not touch game saves):

1. Select `*_list.xlsx` and click **Scan Preview** (blank sheet names expand all sheets in that workbook).
2. Choose an output directory (or **Same as List Folder**) and optionally check **Write UTF-8 BOM** (prevents Chinese garbling when double-clicking CSVs in Windows Excel).
3. Click **Generate All UTF-8 CSVs** (preserves `HH:mm:ss` format and RFC 4180 quoting). Missing files, invalid sheet-name filename characters, or duplicate sheet names across workbooks are flagged in red and halt export until fixed.
