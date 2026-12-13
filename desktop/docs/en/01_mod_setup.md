# In-Game Companion Mod Guide

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

The desktop application cannot read game memory directly. All **trajectory recording, station yard scanning, station/line ID export, and in-game line/terminal updates** are bridged through the **TPF Timetable Toolkit Companion** mod (folder `tpf2_timetable_toolkit_1`) via `.sav.lua`.

---

## 1. Installation & Load Order

1. Install the mod in your local `mods/` directory or subscribe via Steam Workshop.
2. Enable **TPF Timetable Toolkit Companion** in your savegame's mod list.
3. **Place this mod at the very bottom of your load order**:
   - The mod includes the Power Standardization module, which must load after all vehicle mods so it can override their acceleration parameters consistently.

---

## 2. Opening the In-Game Assistant Window

Once loaded into your save, click the **Timetable Assistant** button on the bottom toolbar (the mod UI language automatically follows your game language):
- Idle: `Timetable Assistant`
- Recording: `Timetable Assistant [Recording]` (`[Recording]` highlighted in green)
- Pending desktop imports: Highlighted in amber as `Timetable Assistant [Pending:N]`

---

## 3. The Three In-Game Tabs

### Tab 1: Profiling & Station Yards

Collects the two primary datasets for the desktop app: **benchmark train trajectories** and **station yard layouts**.

#### A. Recording Benchmark Trajectories (for Ruler & Profiling / Door Animation Library)
1. Click **Refresh Lines** (toggle **Rail with Vehicles Only** to hide buses and empty lines).
2. Check one or more lines that meet both requirements:
   - Pure rail line;
   - **Exactly 1 train** assigned to the line (lines with 0 trains, multiple trains, or non-rail vehicles are highlighted in red in the table and rejected with a red error status if selected).
3. Click **Start Recording** and let the train complete its run at normal speed (a full round trip is recommended).
   - **Appending Lines Mid-Recording**: Once recording starts, active lines are **locked and grayed out** with a `[Recording]` tag. To add more single-train rail lines mid-session, click **Refresh Lines**, check the new lines, and click **Add to Recording**.
4. Click **Stop Recording** (automatically refreshes map metadata, stations, line IDs, and `#` waypoints).
5. **Save the game** to write the data to `.sav.lua`, then switch to the desktop app to import.

> [!IMPORTANT]
> **Changing Trains Mid-Recording**:
> - You **may delete** a train from a recorded line mid-recording, or **sell it and buy a brand-new train** assigned to that line (the new train receives a new entity ID, so the previous train's recording stays intact and the new train starts a clean separate entry).
> - **Do NOT modify or replace the vehicle consist in-place** while recording (in-place replacement keeps the same entity ID and mixes two different trains' acceleration curves and door animations into one corrupted record).

#### B. Refreshing Station/Line IDs & `#` Waypoints
- Click **Refresh Station/Line IDs Now** to export all rail stations, line stop/terminal tables, and all rail waypoints prefixed with **`#`** without running any train.
- **Save the game** to sync with the desktop app (ideal when adding new `#` junction waypoints).

#### C. Scanning All Rail Station Yards (for Station Yard Layout / Auto Platform Assignment)
1. Select a **Throat Scan Radius** (default works for most maps; increase for very long hub throats).
2. Click **Scan All Rail Station Yards**, wait ~1 second for confirmation, and **save the game**.
3. Switch to **Station Yard Layout** in the desktop app to import.

#### D. Cache Status Strip & Cleanup
The bottom strip shows live cache sizes and sync states for **Trajectories**, **Stations/Lines**, **Yards**, and **Pending Lines**.
- After importing into the desktop app, click **Clear Trajectories** / **Clear Yards** and **save the game** to immediately release in-game memory and shrink `.sav.lua`.

---

### Tab 2: Power Standardization

Read-only summary of the active EMU and passenger locomotive power curves in your current save.
- To modify parameters, use **Power Standardization (Mod)** in the desktop app, write the config, and **reload your save**.

---

### Tab 3: Line Import

When you enable **Allow Adding Lines**, **Allow Overwriting Existing Lines**, or assign Column 5 platforms in the desktop **Timetable Import** page:
1. Reload the updated save; the bottom button shows `Timetable Assistant [Pending:N]`.
2. Open this tab and click **Inspect Route** on each line to verify its stop order and terminal numbers.
3. Check the verified lines (or click **Select All**), click **Import Selected Lines**, and confirm.
4. The mod safely creates or updates lines and terminals via official engine commands. **Save the game** when finished.
