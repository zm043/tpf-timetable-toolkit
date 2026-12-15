# Backup & Recovery

> [!WARNING]
> **Just noticed a mistake? Stop first!**  
> Do not re-import, overwrite the save, or clear caches right away. If the game still holds an older session in memory, avoid saving over the same slot on exit. Keep your current files and original backups untouched — **always restore using a copy of the backup**.

---

## 1. Safe Habits Before Destructive Operations

1. **Keep a Clean Save Copy**: Save a dedicated backup slot in-game before major imports, return to the main menu, and never target your only backup slot for routine writes.
2. **Back Up Project & Workbooks**: With Excel and the desktop app closed, copy your timetable folder, `.tpft` file, and `.tpft_backups/` folder.
3. **Review Before Confirming**: Prefer **Overwrite Only** for routine updates, and always check the review dialog before confirming.

---

## 2. Recovery by Affected File

### 1. Deleted Project Segments, Rulers, or Yard Crops (`.tpft`)
- Open **Ruler & Profiling → History Snapshots** and restore a prior version by timestamp and action (up to 20 rolling snapshots live in `.tpft_backups/<ProjectName>/`, and a pre-restore snapshot is always created first).
- For minor yard cropping mistakes, use **↩ Undo** inside the station view (or **↺ Restore Original** if the save's yard scan cache is still present).
- Restoring `.tpft` only reverts project modeling data — it does **not** revert modified Excel workbooks or `.sav.lua`.

### 2. Platform Write-Back Overwrote Excel (`*.xlsx`)
1. Close Excel and locate the timestamped `.bak` file next to the workbook (e.g. `R1.xlsx.20261214-103000-123.bak`).
2. **Copy** the `.bak` to a temp folder, rename it back to `R1.xlsx`, verify sheets/rows/Column E, then replace the working file.
3. Re-read timetables and re-solve before attempting another write-back.

### 3. Timetable Cleared or Wrote to the Wrong Save (`.sav.lua`)
- **Case A — Just written from desktop; game has NOT been saved again**: Close the app, find the timestamped backup in the Steam save folder (e.g. `Demo.sav_20261214_103000.lua.backup`), verify `Demo.sav` is unchanged, enable file extensions, **copy** and rename the backup to exact `Demo.sav.lua`, and reload in-game.
- **Case B — Pending lines were already confirmed & saved in-game (or unsure)**: Load your complete pre-import save backup (`.sav` and `.sav.lua` must match from the same point in time; never mix an old `.sav.lua` with a newer `.sav`), then refresh IDs and lookup tables.
- **Case C — New lines exist in-game without timetables**: Not a corruption — simply complete Pass 2 of the [Two-Step New Line Import](./07_timetable_import.md).

### 4. Cleared Track or Yard Caches
- Clearing cache removes temporary data from game memory / `.sav.lua` and does **not** delete data already synced into `.tpft`.
- If unsynced caches were cleared with no backup save, simply re-record or rescan in-game. Automatic timetable backups do not cover cache cleanups or Mod config writes.
