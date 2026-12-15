# Power Standardization (Mod Configuration)

> [!IMPORTANT]
> **Order Matters**: If you intend to enable Power Standardization, **enable it, write the config, and reload your save in-game BEFORE recording your benchmark lines**. Changing power parameters does not retroactively recalculate previously recorded rulers.

---

## 1. Why Use Power Standardization?

In Transport Fever 2, power, tractive effort, and weight vary dramatically across rolling stock mods. Even trains with the same top speed can differ by tens of seconds to minutes over the same section, making it difficult to share a single timetable ruler across multiple train models.

**Power Standardization** normalizes power-to-weight and tractive parameters by top-speed tier when the game loads vehicle data, giving passenger rolling stock in the same speed class consistent acceleration and braking behavior.

> [!NOTE]
> **Scope**: Classification is based on vehicle model properties, not the currently hauled consist. Pure cargo-carrying vehicles are excluded, though pure locomotives with zero passenger/cargo capacity may still match locomotive rules even while hauling freight. Original top speeds are never modified.

---

## 2. Default Strategy

All three toggles are **OFF by default**. If you prefer keeping every mod's original performance feel, no action is needed:

- **1. EMU Power Standardization**: **Off by default**. Enable when running multiple EMU models on a shared speed ruler.
- **2. Passenger Locomotive Standardization** & **Uniform Passenger Coach Weight**: **Off by default**. Enable if you want strict uniformity across locomotive-hauled tiers (e.g., `120 / 140 / 160 km/h`).

> [!TIP]
> **Twin-Unit Locomotives**: The module automatically detects non-carrying twin-unit locomotives (e.g., dual-section HXD/DF units) and halves per-unit power, tractive effort, and weight so coupled pairs don't end up with double power.

---

## 3. Setup Steps

1. **Locate the Mod Directory**:
   - Click **Auto Detect** to locate `mods/tpf2_timetable_toolkit_1` or the Steam Workshop directory, or click **Browse...** to select it manually.
2. **Configure Speed Tiers**:
   - Use **+ Add Split** / **Remove Split** on the speed bar to define tiers (e.g. `0–160`, `160–250`, `250–350`).
   - Adjust values manually or click **Recommended** / **Restore Recommended Tiers & Values** for tested defaults.
3. **Write & Apply**:
   - Click **Write Mod Config** to generate `res/scripts/tpf2_rail_standardizer_user_config.lua` inside the mod folder (no need to edit the built-in `tpf2_rail_standardizer_config.lua`).
   - **Important**: Restart the game or **reload your save** for changes to take effect, then verify active values under **Timetable Assistant → Power Standardization** in-game.
