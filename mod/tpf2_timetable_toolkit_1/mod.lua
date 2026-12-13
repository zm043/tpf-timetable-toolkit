-- TPF Timetable Toolkit Companion (All-in-One 4-in-1 Mod)
-- Integrates:
--   1. Rail Profiler (single-train trajectory recorder + map & rail network metadata)
--   2. Station Yard & Throat Structure Analyzer (platforms, switches, signals, neighbor exits)
--   3. Rail Dynamics Standardizer (RailStd / tpf2_rail_standardizer_user_config.lua loadModel modifier)
--   4. Autofill Rail ID Exporter & In-Game Line Importer (create/update lines & assign terminals)
--
-- IMPORTANT: Place this mod at the BOTTOM of your savegame's mod load order so power
-- standardization applies after all train mods have registered their models.

local stdConfigMod = require "tpf2_rail_standardizer_config"

local function findRange(ranges, speedKmh)
    if type(ranges) ~= "table" or #ranges == 0 then return nil end
    for idx, r in ipairs(ranges) do
        local lo = r.minKmh or 0
        local hi = r.maxKmh or 0
        local isLast = (idx == #ranges)
        if speedKmh >= lo and (speedKmh < hi or (isLast and speedKmh <= hi)) then
            return r
        end
    end
    return nil
end

local function inspectCargoCapabilities(tv)
    local hasPassengers = false
    local hasFreight = false

    local function checkList(list)
        if type(list) ~= "table" then return end
        for _, item in ipairs(list) do
            if type(item) == "table" then
                if item.type == "PASSENGERS" and (item.capacity or 0) > 0 then
                    hasPassengers = true
                elseif type(item.type) == "string" and item.type ~= "PASSENGERS" and (item.capacity or 0) > 0 then
                    hasFreight = true
                end
                if item.loadIndicators then checkList(item.loadIndicators) end
                if item.compartments then
                    for _, comp in ipairs(item.compartments) do checkList(comp) end
                end
            end
        end
    end

    if tv.capacities then checkList(tv.capacities) end
    if tv.compartments then
        for _, comp in ipairs(tv.compartments) do checkList(comp) end
    end
    if tv.compartmentsList then
        for _, cl in ipairs(tv.compartmentsList) do
            if cl and cl.loadConfigs then
                for _, cfg in ipairs(cl.loadConfigs) do
                    if cfg and cfg.cargoEntries then checkList(cfg.cargoEntries) end
                end
            end
        end
    end
    return hasPassengers, hasFreight
end

local function isRailCarrier(tv)
    if not tv then return false end
    local c = tv.carrier
    if c == "RAIL" then return true end
    if api and api.type and api.type.enum and api.type.enum.Carrier and c == api.type.enum.Carrier.RAIL then
        return true
    end
    return false
end

local function getPreferredEngineType(rv)
    if rv.engines and #rv.engines > 0 and rv.engines[1] and rv.engines[1].type then
        return rv.engines[1].type
    end
    return "ELECTRIC"
end

function data()
    return {
        info = {
            minorVersion = 1,
            severityAdd = "NONE",
            severityRemove = "NONE",
            name = _("mod_name"),
            description = _("mod_desc"),
            authors = {
                {
                    name = "TPF Timetable Toolkit",
                    role = "CREATOR",
                },
            },
            tags = { "Script Mod", "Train", "Balance" },
            visible = true,
        },
        runFn = function(settings)
            local CONFIG, isCustom = stdConfigMod.loadEffectiveConfig()
            if isCustom then
                print("[RailStd] Loaded custom config from tpf2_rail_standardizer_user_config.lua (sig="
                    .. tostring(CONFIG.signature or "none") .. ")")
            else
                print("[RailStd] Using built-in default config.")
            end

            addModifier("loadModel", function(fileName, modelData)
                if not modelData or not modelData.metadata then return modelData end
                local rv = modelData.metadata.railVehicle
                local tv = modelData.metadata.transportVehicle
                if not rv or not tv or not isRailCarrier(tv) then return modelData end

                local topSpeedKmh = (rv.topSpeed or 0) * 3.6
                if topSpeedKmh < 10.0 then return modelData end

                local hasPassengers, hasFreight = inspectCargoCapabilities(tv)
                -- Never touch freight-only wagons
                if hasFreight and not hasPassengers then return modelData end

                local hasEngine = (rv.engines ~= nil and #rv.engines > 0)
                local isMultipleUnitOnly = (tv.multipleUnitOnly == true)
                -- Dual-unit / paired unpowered-passenger-free locomotives (e.g. double-section locos
                -- or twin power-cars of push-pull sets under 210 km/h): split loco specs by 0.5 per unit
                -- so two coupled units combine to one standard locomotive.
                local isDoubleUnitLoco = isMultipleUnitOnly and hasEngine
                    and (not hasPassengers) and (not hasFreight)
                    and (topSpeedKmh < 210.0)
                local isEMU = (isMultipleUnitOnly and not isDoubleUnitLoco)
                    or (topSpeedKmh >= 185.0 and hasPassengers)

                if isEMU then
                    if not CONFIG.standardizeEMUs then return modelData end
                    local spec = findRange(CONFIG.emuRanges, topSpeedKmh)
                    if not spec or (spec.kwPerTon or 0) <= 0 then return modelData end

                    local engType = getPreferredEngineType(rv)
                    local w = spec.weightT or 55.0
                    rv.weight = w
                    rv.engines = {
                        {
                            type = engType,
                            power = (spec.kwPerTon or 15.0) * w,
                            tractiveEffort = (spec.knPerTon or 0.70) * w,
                        },
                    }
                    if CONFIG.logModifiedModels then
                        print(string.format("[RailStd] EMU %.0f km/h: %s -> %.0ft, %.0fkW, %.1fkN",
                            topSpeedKmh, tostring(fileName), w, rv.engines[1].power, rv.engines[1].tractiveEffort))
                    end
                elseif (not hasEngine) and hasPassengers then
                    if not CONFIG.standardizeCoaches then return modelData end
                    if topSpeedKmh <= (CONFIG.coachMaxSpeedKmh or 210.0) then
                        rv.weight = CONFIG.coachWeightT or 48.0
                    end
                elseif hasEngine and (not hasPassengers) and (not hasFreight) then
                    if not CONFIG.standardizeLocomotives then return modelData end
                    local lspec = findRange(CONFIG.locoRanges, topSpeedKmh)
                    if lspec and (lspec.powerKw or 0) > 0 then
                        local engType = getPreferredEngineType(rv)
                        local applyHalf = isDoubleUnitLoco and (CONFIG.halveDoubleUnitLocos ~= false)
                        local scale = applyHalf and 0.5 or 1.0
                        rv.weight = (lspec.weightT or 126.0) * scale
                        rv.engines = {
                            {
                                type = engType,
                                power = lspec.powerKw * scale,
                                tractiveEffort = (lspec.tractiveEffortKn or 360.0) * scale,
                            },
                        }
                        if CONFIG.logModifiedModels then
                            print(string.format("[RailStd] %s %.0f km/h: %s -> %.0ft, %.0fkW, %.0fkN",
                                applyHalf and "DoubleLoco(x0.5)" or "Loco",
                                topSpeedKmh, tostring(fileName), rv.weight, rv.engines[1].power, rv.engines[1].tractiveEffort))
                        end
                    end
                end

                return modelData
            end)
        end,
    }
end
