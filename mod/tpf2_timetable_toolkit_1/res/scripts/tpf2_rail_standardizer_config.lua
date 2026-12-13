-- Shared Power Standardization Config Loader for TPF Timetable Toolkit (All-in-One Mod)
-- Used by both mod.lua (loadModel modifier) and rail_profiler.lua (Tab 2 read-only viewer).

local M = {}

M.DEFAULT_CONFIG = {
    standardizeEMUs = true,          -- 动车组 (multipleUnitOnly 或 >=185 km/h 客运列车)
    standardizeCoaches = false,      -- 普速客车车厢 (默认关闭，按需启用)
    standardizeLocomotives = false,  -- 客运机车 (默认关闭，按需启用)
    halveDoubleUnitLocos = true,     -- 双机重联/双节不载客机车单节车重、功率、牵引力折半 (×0.5)
    coachWeightT = 48.0,             -- 普速客车单节标准车重 (t)
    coachMaxSpeedKmh = 210.0,        -- <= 此速度的无动力客车按普速客车处理
    logModifiedModels = false,

    -- 动车组速度区间 (0 ~ 600 km/h): { minKmh, maxKmh, weightT, kwPerTon, knPerTon }
    emuRanges = {
        { minKmh =   0, maxKmh = 130, weightT = 38.0, kwPerTon = 14.0, knPerTon = 0.95 },
        { minKmh = 130, maxKmh = 210, weightT = 52.0, kwPerTon = 11.5, knPerTon = 0.72 },
        { minKmh = 210, maxKmh = 290, weightT = 52.0, kwPerTon = 12.5, knPerTon = 0.65 },
        { minKmh = 290, maxKmh = 370, weightT = 55.0, kwPerTon = 22.0, knPerTon = 0.68 },
        { minKmh = 370, maxKmh = 600, weightT = 50.0, kwPerTon = 28.0, knPerTon = 0.75 },
    },

    -- 客运机车速度区间 (0 ~ 300 km/h): { minKmh, maxKmh, weightT, powerKw, tractiveEffortKn }
    locoRanges = {
        { minKmh =   0, maxKmh = 135, weightT = 126.0, powerKw = 4800.0, tractiveEffortKn = 340.0 },
        { minKmh = 135, maxKmh = 185, weightT = 126.0, powerKw = 7200.0, tractiveEffortKn = 420.0 },
        { minKmh = 185, maxKmh = 300, weightT = 132.0, powerKw = 9600.0, tractiveEffortKn = 480.0 },
    },
}

function M.loadEffectiveConfig()
    local ok, userCfg = pcall(require, "tpf2_rail_standardizer_user_config")
    if ok and type(userCfg) == "table" then
        local merged = {}
        for k, v in pairs(M.DEFAULT_CONFIG) do
            merged[k] = v
        end
        for k, v in pairs(userCfg) do
            merged[k] = v
        end
        return merged, true
    end
    return M.DEFAULT_CONFIG, false
end

return M
