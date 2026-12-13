# Ruler & Profiling & Global Corridors

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

This module is the **network and run-time modeling core**: it converts 5 Hz in-game benchmark recordings into physical track segments, multi-tier speed rulers, and global corridors, and exports accurate reference Excel timetables.

---

## 1. Benchmark Recording Guidelines

1. **One Train per Line**: Each recorded line must have **exactly 1 train**.
2. **Pairing Benchmark & All-Stops Runs**:
   - **To estimate any stop/pass-through combination**: For each speed ruler, record one **non-stop express (benchmark) run** (captures full line speed profile and directional junction pass-through speed boxes) plus one **all-stops run** (captures acceleration/braking penalties at every station).
   - **Single fixed stopping pattern**: If a speed ruler only ever uses one fixed stopping pattern (e.g., an all-stops commuter tier or an express tier stopping only at major hubs), recording that single pattern directly is sufficient.
3. **Separate Speed Tiers**: Rulers such as `120`, `140`, `160`, `250`, and `350 km/h` are stored independently. Physical segment speed envelopes are shared, while ruler eligibility and stop/pass data stay strictly isolated per tier.
4. **Avoid Signal Delays**: Keep the test route clear during recording. Unexpected signal braking dips are immediately visible in the import review chart and can be discarded or re-recorded.
5. **Changing Trains Mid-Recording**: You **may** delete a train on a recorded line or sell it and buy a brand-new train mid-recording (different entity IDs are stored cleanly as separate records), but **never edit/replace the vehicle consist in-place** during recording (keeping the same entity ID mixes two trains' dynamics and door animations into one corrupted record).

---

## 2. Reviewing & Importing Recordings (Zero-Side-Effect Preview)

1. After stopping recording and saving your game, click **Import / Review Save**.
2. In the **Benchmark Review** dialog:
   - The header previews added/updated segments; if a new intermediate station split an old direct segment, a yellow notice lets you clean up the obsolete direct segment in one click.
   - The folded round-trip speed chart highlights:
     - **Red segments**: Wide track spacing (`≥ 3` consecutive samples `> 8.5 m`, possible wrong track/detour);
     - **Orange segments**: Overlapping outbound/return tracks (`≥ 3` consecutive samples `< 1.5 m`, single track / shared track);
     - Unexpected signal slowdowns.
   - **Zero side effects on cancel**: Nothing is written to `.tpft` or `.sav.lua` until you confirm.
3. **When to check Retest Overwrite Mode**:
   - Check **Retest Overwrite Mode** when you realign tracks, remove a slow curve, or downgrade a segment's speed limit (e.g., `160 → 120 km/h`). It clears old speed envelopes, elevation, peak speeds, and junction speed boxes on matched segments/directions before rebuilding them.
4. **Verification Thresholds (Route Overlap & Divergence Rules)**:
   - Click **Thresholds** on the toolbar to tune per-project merge tolerances. When an imported train significantly overlaps an existing physical segment (`≥ 15%` overlap or median lateral distance `< 8.5 m`) yet diverges locally (`> 8.5 m` lateral offset), a three-tier rule applies:
     1. **Divergence ≤ Station Throat Tolerance** (default **`250 m`**, range `50 – 1000 m`): Treated as normal station throat track spread and **merged automatically**.
     2. **Station Throat Tolerance < Divergence ≤ Divergence Warning Limit** (default **`500 m`**, range `150 – 2000 m`): **Prompts for user confirmation** before merging.
     3. **Divergence > Divergence Warning Limit**: **Rejected with an error** to prevent mixing detours or realigned routes into an old segment (for genuine track realignments, delete the old segment first or fix the route in-game and re-record).
   - Increase **Station Throat Tolerance** on maps with very long hub throats to avoid false warnings, or lower it for stricter wrong-track detection.

---

## 3. Map View, Speed Palette & Co-Located Stations

### 1. Speed Color Scale (4-Tier OpenRailwayMap Style)
- **Olive Yellow**: `< 120 km/h`
- **Vivid Orange**: `120 – 200 km/h`
- **Bright Blue**: `200 – 300 km/h`
- **Crimson Red**: `≥ 300 km/h`

### 2. Ruler Data Status Mode
Check **Show Current Ruler Data Status** to inspect data completeness for the selected ruler:
- **Solid Blue dot / solid blue stub**: Stopping data available;
- **Hollow Purple ring / dashed purple stub**: Pass-through data only;
- **Light Gray**: No data for the selected ruler on that segment.

### 3. `#` Waypoints (Junctions) & Lossless Auto-Splitting
- Only rail waypoints whose name begins with **`#`** are recognized (all other waypoints are ignored). Same-name opposite-track waypoints within `≤ 15 m` (and `|dz| ≤ 5 m`) merge automatically into one logical node.
- Recognized `#` waypoints appear as **teal-gray diamonds** and are strictly **pass-through only** (never stopping).
- **Adding a `#` waypoint after recordings already exist**: No need to re-run benchmark trains. Click **Refresh Station/Line IDs Now** in-game, save, and re-import in the desktop app—existing segments, rulers, junction speed boxes, and global corridors are **split losslessly** at the projection point (with 3D elevation protection `|dz| ≤ 5.0 m` so elevated viaduct waypoints never split ground tracks below).

### 4. Co-Located Passenger & Cargo Stations
- For modular stations with co-located passenger and cargo sub-stations (e.g., `Suzhou West` & `Suzhou West Cargo`), the map display offsets the cargo station slightly for legibility.
- Clicking an overlapping area opens an in-place station picker menu (passenger station listed first).
- Some passenger/cargo pairs do not appear separately on the map before any recorded line passes through them; you can still click that station location on the map and select the desired passenger or cargo station from the picker menu.

---

## 4. Managing Rulers & Global Corridors

### 1. Ruler Management
- Switch, **Rename**, or **Merge** rulers in the right-hand **Ruler & Map View** panel.
- Toolbar **Delete Segment** removes a physical track segment across all rulers; **Delete Ruler Data** removes only the current ruler's data on a segment (empty rulers are pruned automatically). Press `Esc` to exit delete mode.

### 2. Global Corridors (Required for Auto Platform Assignment)
The **Global Corridors** panel defines named trunk lines (independent of speed rulers):
1. Click **+ New Corridor** and enter a corridor name.
2. Click stations and `#` waypoints in order on the map to chain them together.
3. The station table below displays exact directional leg run times under the active ruler (`[Pass]` for pass-only stations, `[Waypoint]` for `#` junctions), matching exported XLSX values 1:1.

> [!NOTE]
> Global corridors are required if you use **Auto Platform Assignment** (entered in Column 6 of your timetable Excel so the solver distinguishes parallel corridors at multi-track hubs). If you do not use Auto Platform Assignment, building corridors is optional.

---

## 5. Exporting Reference Timetables (Multi-Leg & Closed-Loop Support)

1. Click **Export Train Timetable** on the toolbar to enter export mode.
2. Choose the target speed ruler and vehicle (for door animation offsets).
3. Click stations along the route to toggle stop/pass status (**Solid Blue = Stop**, **Hollow Purple = Pass**; `#` waypoints stay pass-only).
4. **Multi-leg / reversal / closed-loop routes**:
   - For complex turn-back loops (e.g., `A → C → B → C → A`), click **Next Leg** after finishing a leg to lock it and continue from the last station without visual clutter;
   - For standard round trips, click **Mirror Return & Close** to generate the symmetric return leg in one click;
   - Review the complete route in **Selected Route History** and use **Undo Step** across legs as needed.
5. Click **Generate XLSX** to export directional leg run times. Press `Esc` to exit export mode.

---

## 6. History Snapshots & Rollback

Click **History Snapshots** on the toolbar to inspect up to 20 automatic backups stored in `.tpft_backups/` and restore any snapshot in one click (a pre-restore safety snapshot is taken automatically before rolling back).
