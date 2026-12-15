# Door Animation Library

The **Door Animation Library** collects and manages real vehicle door open/close animation durations and automatically applies them when exporting timetable reference sheets from **Ruler & Profiling**.

---

## 1. Why Measure Door Animation Durations?

In Transport Fever 2, **timetable dwell timers do not start the instant wheels stop, nor do trains depart the instant doors begin closing** — trains stop, play the door-opening animation, wait for boarding/departure time, and then play the door-closing animation before actually accelerating.

Ignoring real door animation durations introduces a **10–20 second systematic error** on every stop and departure.

---

## 2. Collection Methods & "Clean Stop" Filtering

No stopwatch needed — two automatic collection methods are supported:

### Method A: Auto-Extract from Save & Project Rulers

1. Record normal benchmark runs in-game and save (passenger boarding along the way is fine).
2. Click **Collect Vehicle Animations (Save + Project Rulers)**:
   - Scans both `.sav.lua` track caches and existing `.tpft` rulers;
   - **Clean Stop Filtering**: The companion mod detects passenger/cargo changes and timetable holds. Stops with boarding or holds skip door-open sampling (door-close is still recorded), and the shortest clean door-open duration across runs is selected automatically.
3. Results are deduplicated and added to the library.

### Method B: Dedicated Short Test Line (Recommended)

When you have many vehicle types to measure, build a **very short 2-station test line with no passenger demand**, put all target vehicles in a depot, start recording, and dispatch them one by one (selling each after completion before sending the next), then save and click **Collect Vehicle Animations (Save + Project Rulers)**.

> [!IMPORTANT]
> **Two Key Rules for Short-Line Batch Measurement:**
> 1. **Capture the complete sequence**: Each train must complete departing Station 1, arriving at Station 2, and opening its doors — wait until you **at least see the train reverse/turn around at Station 2** before selling it.
> 2. **Collect in small batches**: Collect in the desktop app after every **2–3 vehicles**. Internal in-game vehicle IDs and names can be messy, making large batches difficult to distinguish when renaming.

---

## 3. Renaming & Manual Adjustments

- **Double-click Display Name**: Rename verbose internal consist names into clean short labels (e.g., `CR400AF`). The original raw name is preserved internally for deduplication, so future collections will not create duplicates or overwrite your manual values.
- **Double-click Open / Close Columns**: Enter `0–60` seconds manually (Total is auto-summed). Editing durations marks the entry as manual so future auto-collections skip it; renaming alone does not lock durations.
- **+ Add Vehicle Manually / Delete Selected**: Pre-enter known vehicles before recording or remove obsolete entries.

---

## 4. Integration with Other Pages

- Importing new benchmark runs in **Ruler & Profiling** automatically updates available vehicles here.
- When exporting a timetable in **Ruler & Profiling → Export Train Timetable**, select a library preset (or enter custom durations manually) to apply accurate door-animation corrections.
