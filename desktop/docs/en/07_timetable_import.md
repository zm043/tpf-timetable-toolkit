# Timetable Import & Batch CSV Export

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

Use **Timetable Import** to validate Excel/CSV timetables and write arrival/departure times—and optionally new or updated lines and terminal assignments—into `.sav.lua`. Use **Batch CSV Export** when you need to export all sheets referenced in `*_list.xlsx` as UTF-8 CSV files.

---

## 1. Timetable Import (List Match Mode)

This toolkit uses **List Match Mode (`<save name>_list.xlsx`)** exclusively for reliable multi-line matching.

### 1. Prepare `<save name>_list.xlsx` & Timetable Files (Columns 1–6)
1. In Card 1, select your **root folder** and target `.sav.lua` savegame. For TPF2, select the **TPF2 compatibility version** matching your installed timetable mod (string keys for Timetables 1.2, numeric keys for 1.3–1.5).
2. In Card 2, click **Generate List Template** to create `<save name>_list.xlsx`:
   - **Row 1**: Headings (entries start on Row 2 with no blank rows between them);
   - **Column 1**: In-game **line name**;
   - **Columns 2, 4, 6…**: Timetable **filename** (including `.xlsx` or `.csv` extension);
   - **Columns 3, 5, 7…**: Corresponding **sheet name** (leave empty to read all sheets; ignored for CSV).
3. **Timetable File Column Specification (Columns 1–6)**:

| Column | Field | Required | Format & Blank-Cell Behavior |
| :---: | :--- | :---: | :--- |
| **Column 1** | Index / Notes | Optional | Ignored by both importer and platform solver; use for row numbers, notes, or leave blank |
| **Column 2** | **Station Name** | **Required** | Must match the station lookup table (including any truncation rules) |
| **Column 3** | **Arrival Time** | **Required** | Excel time cell or `HH:mm:ss` / `HH:mm` text |
| **Column 4** | **Departure Time** | **Required** | Excel time cell or `HH:mm:ss` / `HH:mm` text; if equal to arrival and **Skip Zero-Dwell Stops** is enabled, the stop is skipped as a pass-through |
| **Column 5** | Platform / Terminal Number | **Optional (may be blank)** | **May be left blank regardless of whether lines are added or overwritten** (blank = game default terminal assignment). When non-empty, **strictly positive integers only** (`1, 2, 3…`)—text like `"P1"`, `0`, decimals, or conflicting numbers for the same stop across sheets trigger an error |
| **Column 6** | Global Corridor Name | **Only if using Auto Platform Assignment** | Must match a **Global Corridor** in **Ruler & Profiling** on arrival rows when running Auto Platform Assignment; **may remain completely blank otherwise** |

### 2. Station & Line Lookup Tables
- Click **Import Station / Line Data…** to review or update lookup tables (automatically populated from the companion mod's saved data).
- Enable **Line Name Truncation** and customize **Truncation Char…** if you match files using shortened line prefixes (e.g., `G1` from `G1/2 Shanghai–Beijing`).

### 3. Import Options (Card 3)
| Option | Effect |
| :--- | :--- |
| **Ignore Last Data Row** | Skips the final row when it only records a return to the starting station |
| **Timetable Stacking** | Stacks repeated trips on the same route as separate timetable groups |
| **Skip Zero-Dwell Stops** | Omits pass-through stops where arrival time equals departure time |
| **Allow Adding Lines** | Queues lines present in `*_list.xlsx` but missing in-game for creation (strictly verifies all stations exist and are unique) |
| **Allow Overwriting Existing Lines** | Queues existing lines whose stop order or Column 5 terminal numbers changed for update |

### 4. Validate, Review & Apply In-Game
1. Click **Validate & Import Timetables**.
2. Any operation that adds lines, overwrites lines, or modifies terminals opens a **Confirm In-Game Changes** review dialog before writing `.sav.lua`.
3. **Apply in-game**:
   - **Reload the save** in *Transport Fever 2*;
   - Arrival/departure timetables for **existing lines** take effect immediately. If line overwrites or terminal changes were queued, open **`Timetable Assistant [Pending:N]` → Line Import**, inspect and import the selected lines, then save your game.

> [!IMPORTANT]
> **Two-Step Workflow for Brand-New Lines ("Allow Adding Lines")**:  
> In-game timetable entries are keyed by the engine's integer `lineId`, which does not exist until the new line is created in-game. Adding brand-new lines therefore requires two steps:
> 1. **Step 1 (Create Lines)**: Run import in the desktop app → reload the save in-game → open **Timetable Assistant → Line Import** and click **Import Selected Lines** (the engine creates the line, assigns its `lineId`, and refreshes line IDs automatically) → **save the game**.
> 2. **Step 2 (Write Timetables)**: Switch back to the desktop app → click **Import Station / Line Data…** to refresh lookup tables → run **Validate & Import Timetables** once more → **reload the save** in-game so both the new lines and their timetables are active.
>
> *(Existing lines undergoing stop-order overwrites or Column 5 terminal updates already have a `lineId`, so their timetables are written during Step 1 and do not need a second pass.)*

---

## 2. Batch CSV Export

To batch-export all Excel sheets referenced in `*_list.xlsx` into standard UTF-8 CSV files:

1. Select your `*_list.xlsx` file and click **Scan Preview** (reads `(file, sheet)` pairs strictly; empty sheet cells expand all sheets in that workbook).
2. Choose an output directory (or click **Same as List Folder**) and optionally check **Write UTF-8 BOM** (prevents garbled non-ASCII characters when double-clicking CSV files in Excel on Windows).
3. Click **Generate All UTF-8 CSVs** (preserves `HH:mm:ss` formatting and RFC 4180 quoting).

> **Strict Validation**: Missing source files, missing sheet names, sheet names that are invalid filenames (illegal characters `/ \ : * ? " < > |`, leading/trailing spaces, trailing dots, Windows reserved names), or duplicate output filenames across workbooks are flagged in red and abort export until fixed.
