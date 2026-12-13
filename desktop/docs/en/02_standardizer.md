# Power Standardization (Mod)

> **Coming Soon**: Support for **Transport Fever 3** is currently in development.

## 1. Purpose

In *Transport Fever 2*, vehicle mods vary widely in power, tractive effort, and weight. Two passenger trains rated for the same top speed can accelerate at vastly different rates, making it difficult to share a single timetable speed ruler without accumulating tens of seconds or minutes of drift.

**Power Standardization** unifies power-to-weight and tractive effort curves by top-speed tier when vehicle models load, giving trains in the same speed class consistent acceleration and braking behavior.

> [!NOTE]
> **Scope Boundary**: This module affects **passenger multiple units (EMUs), passenger locomotives, and passenger coaches only**. Freight vehicles are never modified, and original vehicle top speeds remain unchanged.

---

## 2. Recommended Defaults

- **1. EMU Power Standardization**: **Enabled by default**. High-speed and regional EMUs commonly share speed tiers and benefit most from unified dynamics.
- **2. Passenger Locomotive Standardization & Uniform Coach Weight**: **Disabled by default** to preserve individual locomotive feel unless you explicitly want uniform conventional speed rulers (e.g., 120 / 140 / 160 km/h).

> **Double-Unit Locomotives**: Articulated/double-unit non-passenger locomotives (`multipleUnitOnly` with engine, no passengers/freight, top speed `< 210 km/h`) automatically have per-unit power, tractive effort, and weight **halved** so paired units do not double their output.

---

## 3. Configuration Steps

1. **Locate the Companion Mod**:
   - Click **Auto Detect** to locate `tpf2_timetable_toolkit_1` in local `mods/` or Steam Workshop folders, or click **Browse…** to select it manually.
2. **Edit Speed Tiers & Parameters**:
   - Use **+ Add Split** / **Delete Split** on the speed bar to define speed tiers (e.g., `0–160`, `160–250`, `250–350 km/h`).
   - Adjust values per tier card or click **Recommended** / **Restore Recommended Tiers & Values** to revert to tested defaults.
3. **Write & Reload**:
   - Click **Write Mod Config** to update `tpf2_rail_standardizer_config.lua` inside the mod folder.
   - **Reload your savegame** for changes to take effect; verify active parameters under **Timetable Assistant → Power Standardization** in-game.
