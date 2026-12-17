-- TPF Timetable Toolkit Companion (All-in-One v4)
-- Engine Thread: handleEvent, update, save, load
-- GUI Thread: guiUpdate, 3-Tab Window (标尺测算 & 站场 | 动力标准化 | 线路导入)

local okStdCfg, stdConfigMod = pcall(require, "tpf2_rail_standardizer_config")

-- ================= Localization (Follows Game Language via strings.lua) =================
-- NOTE: In TPF2, global _() is only active at script load time (not inside runtime GUI callbacks),
-- so all localization keys MUST be eagerly resolved into STRINGS_CACHE at module load time.

local function _raw(key)
    if type(_) == "function" then
        local ok, val = pcall(_, key)
        if ok and type(val) == "string" then
            return val
        end
    end
    return key
end

local STRINGS_CACHE = {
    ["tpft_bar_btn_idle"] = _raw("tpft_bar_btn_idle"),
    ["tpft_bar_btn_pending_fmt"] = _raw("tpft_bar_btn_pending_fmt"),
    ["tpft_bar_btn_rec"] = _raw("tpft_bar_btn_rec"),
    ["tpft_btn_add_rec"] = _raw("tpft_btn_add_rec"),
    ["tpft_btn_cancel"] = _raw("tpft_btn_cancel"),
    ["tpft_btn_clear_cache"] = _raw("tpft_btn_clear_cache"),
    ["tpft_btn_clear_pending"] = _raw("tpft_btn_clear_pending"),
    ["tpft_btn_clear_stations"] = _raw("tpft_btn_clear_stations"),
    ["tpft_btn_confirm_delete"] = _raw("tpft_btn_confirm_delete"),
    ["tpft_btn_confirm_import"] = _raw("tpft_btn_confirm_import"),
    ["tpft_btn_export_ids"] = _raw("tpft_btn_export_ids"),
    ["tpft_btn_filter_rail"] = _raw("tpft_btn_filter_rail"),
    ["tpft_btn_filter_rail_on"] = _raw("tpft_btn_filter_rail_on"),
    ["tpft_btn_import_selected"] = _raw("tpft_btn_import_selected"),
    ["tpft_btn_refresh"] = _raw("tpft_btn_refresh"),
    ["tpft_btn_refresh_import"] = _raw("tpft_btn_refresh_import"),
    ["tpft_btn_scan_stations"] = _raw("tpft_btn_scan_stations"),
    ["tpft_btn_select_all"] = _raw("tpft_btn_select_all"),
    ["tpft_btn_select_none"] = _raw("tpft_btn_select_none"),
    ["tpft_btn_start_rec"] = _raw("tpft_btn_start_rec"),
    ["tpft_btn_stop_rec"] = _raw("tpft_btn_stop_rec"),
    ["tpft_btn_unselect_all"] = _raw("tpft_btn_unselect_all"),
    ["tpft_btn_view_route"] = _raw("tpft_btn_view_route"),
    ["tpft_confirm_clear_msg"] = _raw("tpft_confirm_clear_msg"),
    ["tpft_confirm_clear_title"] = _raw("tpft_confirm_clear_title"),
    ["tpft_confirm_discard_msg"] = _raw("tpft_confirm_discard_msg"),
    ["tpft_confirm_discard_title"] = _raw("tpft_confirm_discard_title"),
    ["tpft_confirm_import_title"] = _raw("tpft_confirm_import_title"),
    ["tpft_err_multi_veh"] = _raw("tpft_err_multi_veh"),
    ["tpft_err_no_line"] = _raw("tpft_err_no_line"),
    ["tpft_err_no_new_line"] = _raw("tpft_err_no_new_line"),
    ["tpft_err_non_rail"] = _raw("tpft_err_non_rail"),
    ["tpft_err_zero_veh"] = _raw("tpft_err_zero_veh"),
    ["tpft_guide_text"] = _raw("tpft_guide_text"),
    ["tpft_import_empty"] = _raw("tpft_import_empty"),
    ["tpft_import_guide"] = _raw("tpft_import_guide"),
    ["tpft_line_rec_tag"] = _raw("tpft_line_rec_tag"),
    ["tpft_power_hint"] = _raw("tpft_power_hint"),
    ["tpft_power_unavailable"] = _raw("tpft_power_unavailable"),
    ["tpft_s001"] = _raw("tpft_s001"),
    ["tpft_s002"] = _raw("tpft_s002"),
    ["tpft_s003"] = _raw("tpft_s003"),
    ["tpft_s004"] = _raw("tpft_s004"),
    ["tpft_s005"] = _raw("tpft_s005"),
    ["tpft_s006"] = _raw("tpft_s006"),
    ["tpft_s007"] = _raw("tpft_s007"),
    ["tpft_s008"] = _raw("tpft_s008"),
    ["tpft_s009"] = _raw("tpft_s009"),
    ["tpft_s010"] = _raw("tpft_s010"),
    ["tpft_s011"] = _raw("tpft_s011"),
    ["tpft_s012"] = _raw("tpft_s012"),
    ["tpft_s013"] = _raw("tpft_s013"),
    ["tpft_s014"] = _raw("tpft_s014"),
    ["tpft_s015"] = _raw("tpft_s015"),
    ["tpft_s016"] = _raw("tpft_s016"),
    ["tpft_s017"] = _raw("tpft_s017"),
    ["tpft_s018"] = _raw("tpft_s018"),
    ["tpft_s019"] = _raw("tpft_s019"),
    ["tpft_s020"] = _raw("tpft_s020"),
    ["tpft_s021"] = _raw("tpft_s021"),
    ["tpft_s022"] = _raw("tpft_s022"),
    ["tpft_s023"] = _raw("tpft_s023"),
    ["tpft_s024"] = _raw("tpft_s024"),
    ["tpft_s025"] = _raw("tpft_s025"),
    ["tpft_s026"] = _raw("tpft_s026"),
    ["tpft_s027"] = _raw("tpft_s027"),
    ["tpft_s028"] = _raw("tpft_s028"),
    ["tpft_s029"] = _raw("tpft_s029"),
    ["tpft_s030"] = _raw("tpft_s030"),
    ["tpft_s031"] = _raw("tpft_s031"),
    ["tpft_s032"] = _raw("tpft_s032"),
    ["tpft_s033"] = _raw("tpft_s033"),
    ["tpft_s034"] = _raw("tpft_s034"),
    ["tpft_s035"] = _raw("tpft_s035"),
    ["tpft_s036"] = _raw("tpft_s036"),
    ["tpft_s037"] = _raw("tpft_s037"),
    ["tpft_s038"] = _raw("tpft_s038"),
    ["tpft_s039"] = _raw("tpft_s039"),
    ["tpft_s040"] = _raw("tpft_s040"),
    ["tpft_s041"] = _raw("tpft_s041"),
    ["tpft_s042"] = _raw("tpft_s042"),
    ["tpft_s043"] = _raw("tpft_s043"),
    ["tpft_s044"] = _raw("tpft_s044"),
    ["tpft_s045"] = _raw("tpft_s045"),
    ["tpft_s046"] = _raw("tpft_s046"),
    ["tpft_s047"] = _raw("tpft_s047"),
    ["tpft_s048"] = _raw("tpft_s048"),
    ["tpft_s049"] = _raw("tpft_s049"),
    ["tpft_s050"] = _raw("tpft_s050"),
    ["tpft_s051"] = _raw("tpft_s051"),
    ["tpft_s052"] = _raw("tpft_s052"),
    ["tpft_s053"] = _raw("tpft_s053"),
    ["tpft_s054"] = _raw("tpft_s054"),
    ["tpft_s055"] = _raw("tpft_s055"),
    ["tpft_s056"] = _raw("tpft_s056"),
    ["tpft_s057"] = _raw("tpft_s057"),
    ["tpft_s058"] = _raw("tpft_s058"),
    ["tpft_s059"] = _raw("tpft_s059"),
    ["tpft_s060"] = _raw("tpft_s060"),
    ["tpft_s061"] = _raw("tpft_s061"),
    ["tpft_s062"] = _raw("tpft_s062"),
    ["tpft_s063"] = _raw("tpft_s063"),
    ["tpft_s064"] = _raw("tpft_s064"),
    ["tpft_s065"] = _raw("tpft_s065"),
    ["tpft_s066"] = _raw("tpft_s066"),
    ["tpft_s067"] = _raw("tpft_s067"),
    ["tpft_s068"] = _raw("tpft_s068"),
    ["tpft_s069"] = _raw("tpft_s069"),
    ["tpft_s070"] = _raw("tpft_s070"),
    ["tpft_s071"] = _raw("tpft_s071"),
    ["tpft_s072"] = _raw("tpft_s072"),
    ["tpft_s073"] = _raw("tpft_s073"),
    ["tpft_s074"] = _raw("tpft_s074"),
    ["tpft_s075"] = _raw("tpft_s075"),
    ["tpft_s076"] = _raw("tpft_s076"),
    ["tpft_s077"] = _raw("tpft_s077"),
    ["tpft_s078"] = _raw("tpft_s078"),
    ["tpft_s079"] = _raw("tpft_s079"),
    ["tpft_s080"] = _raw("tpft_s080"),
    ["tpft_s081"] = _raw("tpft_s081"),
    ["tpft_s082"] = _raw("tpft_s082"),
    ["tpft_s083"] = _raw("tpft_s083"),
    ["tpft_s084"] = _raw("tpft_s084"),
    ["tpft_s085"] = _raw("tpft_s085"),
    ["tpft_s086"] = _raw("tpft_s086"),
    ["tpft_s087"] = _raw("tpft_s087"),
    ["tpft_s088"] = _raw("tpft_s088"),
    ["tpft_s089"] = _raw("tpft_s089"),
    ["tpft_s090"] = _raw("tpft_s090"),
    ["tpft_s091"] = _raw("tpft_s091"),
    ["tpft_status_added_rec"] = _raw("tpft_status_added_rec"),
    ["tpft_status_cleared"] = _raw("tpft_status_cleared"),
    ["tpft_status_exported"] = _raw("tpft_status_exported"),
    ["tpft_status_ready"] = _raw("tpft_status_ready"),
    ["tpft_status_recording"] = _raw("tpft_status_recording"),
    ["tpft_status_scan_cleared"] = _raw("tpft_status_scan_cleared"),
    ["tpft_status_scan_sent"] = _raw("tpft_status_scan_sent"),
    ["tpft_status_stopped"] = _raw("tpft_status_stopped"),
    ["tpft_tab_import"] = _raw("tpft_tab_import"),
    ["tpft_tab_power"] = _raw("tpft_tab_power"),
    ["tpft_tab_profiler"] = _raw("tpft_tab_profiler"),
    ["tpft_veh_none"] = _raw("tpft_veh_none"),
    ["tpft_veh_other_fmt"] = _raw("tpft_veh_other_fmt"),
    ["tpft_veh_rail_fmt"] = _raw("tpft_veh_rail_fmt"),
    ["tpft_win_title"] = _raw("tpft_win_title"),
}

local function L(key)
    return STRINGS_CACHE[key] or _raw(key)
end

local TEXT = {
    bar_btn_idle          = L("tpft_bar_btn_idle"),
    bar_btn_rec           = L("tpft_bar_btn_rec"),
    bar_btn_pending_fmt   = L("tpft_bar_btn_pending_fmt"),
    win_title             = L("tpft_win_title"),
    tab_profiler          = L("tpft_tab_profiler"),
    tab_power             = L("tpft_tab_power"),
    tab_import            = L("tpft_tab_import"),
    guide_text            = L("tpft_guide_text"),
    btn_refresh           = L("tpft_btn_refresh"),
    btn_unselect_all      = L("tpft_btn_unselect_all"),
    btn_filter_rail       = L("tpft_btn_filter_rail"),
    btn_filter_rail_on    = L("tpft_btn_filter_rail_on"),
    btn_start_rec         = L("tpft_btn_start_rec"),
    btn_stop_rec          = L("tpft_btn_stop_rec"),
    btn_add_rec           = L("tpft_btn_add_rec"),
    err_no_new_line       = L("tpft_err_no_new_line"),
    status_added_rec      = L("tpft_status_added_rec"),
    line_rec_tag          = L("tpft_line_rec_tag"),
    btn_clear_cache       = L("tpft_btn_clear_cache"),
    btn_export_ids        = L("tpft_btn_export_ids"),
    btn_scan_stations     = L("tpft_btn_scan_stations"),
    btn_clear_stations    = L("tpft_btn_clear_stations"),
    confirm_clear_title   = L("tpft_confirm_clear_title"),
    confirm_clear_msg     = L("tpft_confirm_clear_msg"),
    btn_confirm_delete    = L("tpft_btn_confirm_delete"),
    btn_cancel            = L("tpft_btn_cancel"),
    status_ready          = L("tpft_status_ready"),
    status_recording      = L("tpft_status_recording"),
    status_stopped        = L("tpft_status_stopped"),
    status_cleared        = L("tpft_status_cleared"),
    status_exported       = L("tpft_status_exported"),
    status_scan_sent      = L("tpft_status_scan_sent"),
    status_scan_cleared   = L("tpft_status_scan_cleared"),
    err_no_line           = L("tpft_err_no_line"),
    err_zero_veh          = L("tpft_err_zero_veh"),
    err_multi_veh         = L("tpft_err_multi_veh"),
    err_non_rail          = L("tpft_err_non_rail"),
    veh_none              = L("tpft_veh_none"),
    veh_rail_fmt          = L("tpft_veh_rail_fmt"),
    veh_other_fmt         = L("tpft_veh_other_fmt"),
    power_hint            = L("tpft_power_hint"),
    power_unavailable     = L("tpft_power_unavailable"),
    import_guide          = L("tpft_import_guide"),
    import_empty          = L("tpft_import_empty"),
    btn_select_all        = L("tpft_btn_select_all"),
    btn_select_none       = L("tpft_btn_select_none"),
    btn_refresh_import    = L("tpft_btn_refresh_import"),
    btn_import_selected   = L("tpft_btn_import_selected"),
    btn_clear_pending     = L("tpft_btn_clear_pending"),
    btn_view_route        = L("tpft_btn_view_route"),
    confirm_import_title  = L("tpft_confirm_import_title"),
    btn_confirm_import    = L("tpft_btn_confirm_import"),
    confirm_discard_title = L("tpft_confirm_discard_title"),
    confirm_discard_msg   = L("tpft_confirm_discard_msg"),
}

local DEFAULT_LINE_COLORS = {
    { 0.96, 0.19, 0.21 }, { 1.00, 0.93, 0.13 }, { 0.40, 0.87, 0.25 }, { 0.27, 0.69, 1.00 },
    { 0.79, 0.30, 0.81 }, { 0.92, 0.46, 0.15 }, { 0.54, 0.31, 0.15 }, { 0.00, 0.43, 0.12 },
    { 0.16, 0.31, 0.57 }, { 0.37, 0.17, 0.53 }, { 0.83, 0.39, 0.44 }, { 0.84, 0.64, 0.30 },
    { 0.71, 0.83, 0.40 }, { 0.40, 0.82, 0.65 }, { 0.62, 0.54, 0.82 }, { 0.49, 0.16, 0.29 },
    { 0.34, 0.32, 0.24 }, { 0.47, 0.52, 0.21 }, { 0.07, 0.56, 0.60 }, { 0.40, 0.25, 0.83 },
}

local Profiler = {
    -- ================= Engine Thread State =================
    isRecording = false,
    lastSampleTimeSec = -1.0,
    sampleIntervalSec = 0.18,
    selectedLineSet = {},
    activeSession = nil,
    edgeToStationGroup = {},
    lastAutoCollectClock = 0,
    lastQuickCheckClock = 0,
    lastLineCount = -1,
    lastStationConCount = -1,
    hasCollectedOnce = false,

    savedData = {
        version = 4,
        cacheMetaRev = 0,
        sessionSeq = 0,
        stations = {},
        lines = {},
        mapInfo = {},
        nodes = {},
        lineDetails = {},
        stationsLinesGen = 0,
        stationsSyncedGen = 0,
        stationsSyncedAt = "",
        linesSyncedGen = 0,
        linesSyncedAt = "",
        stationsLinesClearedByUser = false,
        sessions = {},
        lastSessionsClearedAt = "",
        stationStructures = {
            version = 2,
            throatRadiusM = 600,
            stations = {},
        },
        stationStructuresGen = 0,
        stationStructuresSyncedGen = 0,
        stationStructuresSyncedAt = "",
        lastYardClearedAt = "",
        pendingImportRevision = 0,
        pendingLineImports = {},
        pendingImportClearedByImport = false,
        pendingImportLastImportedCount = 0,
    },

    -- ================= GUI Thread State =================
    guiInitialized = false,
    guiIsRecording = false,
    guiBarLabel = nil,
    guiBarTagLabel = nil,
    guiWindow = nil,
    guiTabWidget = nil,
    guiConfirmWindow = nil,
    guiGenericConfirmWindow = nil,
    guiGenericConfirmMsgView = nil,
    guiGenericConfirmOnOk = nil,
    guiImportConfirmWindow = nil,
    guiImportConfirmMsgView = nil,
    guiDiscardConfirmWindow = nil,

    -- Tab 1 widgets
    guiLineTable = nil,
    guiStatusLabel = nil,
    guiRecBtnLabel = nil,
    guiAddRecBtn = nil,
    guiFilterBtnLabel = nil,
    guiFilterRailOnly = true,
    guiSelectedLines = {},
    guiRecordingLines = {},
    guiRadiusM = 600,
    guiRadiusSelectedByUser = false,
    guiRadiusLabel = nil,
    guiRadiusToggles = {},

    -- Tab 2 widgets
    guiPowerSourceLabel = nil,
    guiPowerTogglesLabel = nil,
    guiEmuTable = nil,
    guiLocoTable = nil,

    -- Tab 3 widgets
    guiImportSummaryLabel = nil,
    guiImportTable = nil,
    guiImportDetailLabel = nil,
    guiImportStatusLabel = nil,
    guiImportBusy = false,
    guiLoadedImportRev = -1,
    guiPendingImports = {},
    guiPendingChecked = {},
    guiSelectedImportKey = nil,

    -- Compact cache status strip widgets (embedded in Tab 1)
    guiLoadedCacheKey = "",
    guiCacheSummary = nil,
    guiCacheSessLabel = nil,
    guiCacheStLnLabel = nil,
    guiCacheYardLabel = nil,
    guiCachePendingLabel = nil,

    pendingQueue = {},
}

-- ============================================================
-- Shared Pure Helpers
-- ============================================================

local function makeNextGen(prevGen)
    -- StartGameSim compares two ScriptSave results. Advance even legacy timestamp
    -- generations deterministically, without consulting the system clock.
    return math.max(0, tonumber(prevGen) or 0) + 1
end

local function bumpCacheMetaRev()
    Profiler.savedData.cacheMetaRev = (tonumber(Profiler.savedData.cacheMetaRev) or 0) + 1
end

local function round1(v)
    if type(v) ~= "number" then return 0 end
    return math.floor(v * 10 + 0.5) / 10
end

local function round2(v)
    if type(v) ~= "number" then return 0 end
    return math.floor(v * 100 + 0.5) / 100
end

local function round3(v)
    if type(v) ~= "number" then return 0 end
    return math.floor(v * 1000 + 0.5) / 1000
end

local function dist2D(x1, y1, x2, y2)
    local dx = x2 - x1
    local dy = y2 - y1
    return math.sqrt(dx * dx + dy * dy)
end

local function distPointToSeg2D(px, py, ax, ay, bx, by)
    local dx = bx - ax
    local dy = by - ay
    local len2 = dx * dx + dy * dy
    if len2 < 1e-6 then
        return dist2D(px, py, ax, ay)
    end
    local t = ((px - ax) * dx + (py - ay) * dy) / len2
    if t < 0 then t = 0 elseif t > 1 then t = 1 end
    return dist2D(px, py, ax + t * dx, ay + t * dy)
end

local function getGameTimeSec()
    local ok, gt = pcall(function()
        local world = api.engine.util.getWorld()
        return api.engine.getComponent(world, api.type.ComponentType.GAME_TIME)
    end)
    if ok and gt and gt.gameTime then
        return gt.gameTime / 1000.0
    end
    local ok2, gt2 = pcall(function()
        return api.engine.getComponent(0, 16)
    end)
    if ok2 and gt2 and gt2.gameTime then
        return gt2.gameTime / 1000.0
    end
    return 0.0
end

local function getEntityName(entityId)
    local ok, nc = pcall(function()
        return api.engine.getComponent(entityId, api.type.ComponentType.NAME)
    end)
    if ok and nc and type(nc.name) == "string" and #nc.name > 0 then
        return nc.name
    end
    local ok2, ent = pcall(function()
        return game.interface.getEntity(entityId)
    end)
    if ok2 and ent and type(ent.name) == "string" and #ent.name > 0 then
        return ent.name
    end
    return tostring(entityId)
end

local function getEntityPosition(entityId)
    local ok, ent = pcall(function()
        return game.interface.getEntity(entityId)
    end)
    if ok and ent and ent.position then
        return ent.position[1], ent.position[2], ent.position[3] or 0
    end
    local ok2, bn = pcall(function()
        return api.engine.getComponent(entityId, api.type.ComponentType.BASE_NODE)
    end)
    if ok2 and bn and bn.position then
        return bn.position.x or bn.position[1], bn.position.y or bn.position[2], bn.position.z or bn.position[3] or 0
    end
    return nil, nil, nil
end

local function getVehicleSpeedMs(vehId)
    local ok, mv = pcall(function()
        return api.engine.getComponent(vehId, api.type.ComponentType.MOVE_PATH)
    end)
    if ok and mv and mv.dyn and type(mv.dyn.speed) == "number" then
        return mv.dyn.speed
    end
    local ok2, ent = pcall(function()
        return game.interface.getEntity(vehId)
    end)
    if ok2 and ent and type(ent.speed) == "number" then
        return ent.speed
    end
    return 0.0
end

local function extractEdgeEntity(edgeObj)
    if edgeObj == nil then return nil end
    local t = type(edgeObj)
    if t == "number" then return edgeObj end
    if t == "table" or t == "userdata" then
        local ok1, e1 = pcall(function() return edgeObj.entity end)
        if ok1 and type(e1) == "number" then return e1 end
        local ok2, e2 = pcall(function() return edgeObj.edgeId and edgeObj.edgeId.entity end)
        if ok2 and type(e2) == "number" then return e2 end
    end
    return nil
end

local function getVehicleCurrentEdgeEntity(vehId)
    local ok, mv = pcall(function()
        return api.engine.getComponent(vehId, api.type.ComponentType.MOVE_PATH)
    end)
    if not ok or not mv or not mv.path or not mv.path.edges or #mv.path.edges == 0 then
        return nil
    end
    local idx = 1
    local okIdx, dynIdx = pcall(function()
        if mv.dyn and mv.dyn.pathPos and type(mv.dyn.pathPos.edgeIndex) == "number" then
            return mv.dyn.pathPos.edgeIndex + 1
        end
        return nil
    end)
    if okIdx and type(dynIdx) == "number" and dynIdx >= 1 and dynIdx <= #mv.path.edges then
        idx = dynIdx
    end
    local eid = extractEdgeEntity(mv.path.edges[idx])
    if eid then return eid end
    if idx ~= 1 then
        return extractEdgeEntity(mv.path.edges[1])
    end
    return nil
end

local function getStation2ConstructionMapSafe()
    local ok, m = pcall(function()
        if api.engine.system and api.engine.system.streetConnectorSystem
            and api.engine.system.streetConnectorSystem.getStation2ConstructionMap then
            return api.engine.system.streetConnectorSystem.getStation2ConstructionMap()
        end
        return nil
    end)
    if ok and m then return m end
    return nil
end

local function getConstructionTrackInfo(conId, conInfoCache)
    if not conId or conId <= 0 then return nil end
    if conInfoCache and conInfoCache[conId] ~= nil then
        return conInfoCache[conId]
    end
    local info = {
        hasTrack = false,
        stationCount = 0,
        x = nil,
        y = nil,
        z = nil,
        trackEdgeSet = nil,
        trackNodeSet = nil,
        streetEdgeSet = nil,
        streetNodeSet = nil,
    }
    local ok, con = pcall(function()
        return api.engine.getComponent(conId, api.type.ComponentType.CONSTRUCTION)
    end)
    if ok and con then
        info.stationCount = (con.stations and #con.stations) or 0
        if con.frozenEdges then
            for _, rawEid in ipairs(con.frozenEdges) do
                local eid = (type(rawEid) == "table" and rawEid.entity) or rawEid
                if eid and api.engine.getComponent(eid, api.type.ComponentType.BASE_EDGE_TRACK) ~= nil then
                    info.hasTrack = true
                    break
                end
            end
            -- For multi-station modular hubs (e.g. rail station + attached bus stop),
            -- index this single construction's frozen track/street edges & nodes (only ~20-80 edges)
            if info.hasTrack and info.stationCount > 1 then
                local teSet, tnSet, seSet, snSet = {}, {}, {}, {}
                for _, rawEid in ipairs(con.frozenEdges) do
                    local eid = (type(rawEid) == "table" and rawEid.entity) or rawEid
                    if eid then
                        local isTrk = api.engine.getComponent(eid, api.type.ComponentType.BASE_EDGE_TRACK) ~= nil
                        local isStr = (not isTrk) and (api.engine.getComponent(eid, api.type.ComponentType.BASE_EDGE_STREET) ~= nil)
                        if isTrk or isStr then
                            local be = api.engine.getComponent(eid, api.type.ComponentType.BASE_EDGE)
                            if isTrk then
                                teSet[eid] = true
                                if be then
                                    if be.node0 then tnSet[be.node0] = true end
                                    if be.node1 then tnSet[be.node1] = true end
                                end
                            else
                                seSet[eid] = true
                                if be then
                                    if be.node0 then snSet[be.node0] = true end
                                    if be.node1 then snSet[be.node1] = true end
                                end
                            end
                        end
                    end
                end
                info.trackEdgeSet = teSet
                info.trackNodeSet = tnSet
                info.streetEdgeSet = seSet
                info.streetNodeSet = snSet
            end
        end
        pcall(function()
            if con.transf and con.transf.cols then
                local c3 = con.transf:cols(3)
                if c3 and type(c3.x) == "number" then
                    info.x = c3.x
                    info.y = c3.y
                    info.z = c3.z or 0
                end
            end
        end)
    end
    if conInfoCache then conInfoCache[conId] = info end
    return info
end

local function checkTerminalIsRail(st, conInfo)
    if not st or not st.terminals or #st.terminals == 0 then return nil end
    local term = st.terminals[1]
    local vn = term and term.vehicleNodeId or nil
    if not vn or not vn.entity then return nil end
    local entId = vn.entity

    if conInfo then
        if conInfo.trackEdgeSet and conInfo.trackEdgeSet[entId] then return true end
        if conInfo.trackNodeSet and conInfo.trackNodeSet[entId] then return true end
        if conInfo.streetEdgeSet and conInfo.streetEdgeSet[entId] then return false end
        if conInfo.streetNodeSet and conInfo.streetNodeSet[entId] then return false end
    end

    if api.engine.getComponent(entId, api.type.ComponentType.BASE_EDGE_TRACK) ~= nil then
        return true
    end
    if api.engine.getComponent(entId, api.type.ComponentType.BASE_EDGE_STREET) ~= nil then
        return false
    end

    local okTn, tn = pcall(function()
        return api.engine.getComponent(entId, api.type.ComponentType.TRANSPORT_NETWORK)
    end)
    if okTn and tn and tn.edges then
        local tmEnum = api.type and api.type.enum and api.type.enum.TransportMode or nil
        local trainIdx = tmEnum and tmEnum.TRAIN or nil
        local eTrainIdx = tmEnum and tmEnum.ELECTRIC_TRAIN or nil
        local targetIdx = vn.index
        local foundNodeEdge = false
        for _, te in ipairs(tn.edges) do
            local match = (targetIdx == nil)
                or (te.conns and ((te.conns[1] and te.conns[1].index == targetIdx)
                    or (te.conns[2] and te.conns[2].index == targetIdx)))
            if match and te.transportModes then
                foundNodeEdge = true
                if (trainIdx ~= nil and (te.transportModes[trainIdx + 1] or 0) > 0)
                    or (eTrainIdx ~= nil and (te.transportModes[eTrainIdx + 1] or 0) > 0) then
                    return true
                end
            end
        end
        if foundNodeEdge then
            return false
        end
    end
    return nil
end

-- O(1) rail check for a single STATION entity (ZERO global CONSTRUCTION scan!).
-- Accurately excludes roadside bus/tram/truck stops, pure bus/port/air constructions,
-- AND attached bus sub-stations inside modular train hubs (e.g. 南京南).
local function isStationEntityRail(stId, stComp, s2cMap, conInfoCache)
    local conId = s2cMap and s2cMap[stId] or nil
    if not conId then
        local okC, cid = pcall(function()
            if api.engine.system and api.engine.system.streetConnectorSystem
                and api.engine.system.streetConnectorSystem.getConstructionEntityForStation then
                return api.engine.system.streetConnectorSystem.getConstructionEntityForStation(stId)
            end
            return -1
        end)
        if okC and cid and cid > 0 then conId = cid end
    end

    if conId and conId > 0 then
        local cinfo = getConstructionTrackInfo(conId, conInfoCache)
        if not cinfo or not cinfo.hasTrack then
            return false, conId
        end
        if cinfo.stationCount <= 1 then
            return true, conId
        end
        local st = stComp
        if not st then
            local okSt, s = pcall(function()
                return api.engine.getComponent(stId, api.type.ComponentType.STATION)
            end)
            if okSt then st = s end
        end
        local byTerm = checkTerminalIsRail(st, cinfo)
        if byTerm ~= nil then
            return byTerm, conId
        end
        local okEnt, ent = pcall(function() return game.interface.getEntity(stId) end)
        if okEnt and ent and ent.carriers then
            return (ent.carriers.RAIL == true), conId
        end
        return true, conId
    end

    local st = stComp
    if not st then
        local okSt, s = pcall(function()
            return api.engine.getComponent(stId, api.type.ComponentType.STATION)
        end)
        if okSt then st = s end
    end
    local byTerm = checkTerminalIsRail(st, nil)
    if byTerm ~= nil then
        return byTerm, nil
    end
    return false, nil
end

-- Unified 1-based RAIL platform mapping for a STATION_GROUP:
-- Returns array where result[plat1Based] = { stationIdx0, stationEntityId, terminalIdx0, term }
-- Skips attached bus/tram/truck sub-stations inside modular train stations (e.g. 南京南).
local function getRailTerminalsForStationGroup(sgId, s2cMap, conInfoCache)
    local list = {}
    local okSg, sg = pcall(function()
        return api.engine.getComponent(sgId, api.type.ComponentType.STATION_GROUP)
    end)
    if not okSg or not sg or not sg.stations then return list end

    for stIdx, stId in ipairs(sg.stations) do
        local okSt, st = pcall(function()
            return api.engine.getComponent(stId, api.type.ComponentType.STATION)
        end)
        if okSt and st and st.terminals and (#st.terminals > 0) then
            local isRail = isStationEntityRail(stId, st, s2cMap, conInfoCache)
            if isRail then
                for termIdx, term in ipairs(st.terminals) do
                    list[#list + 1] = {
                        stationIdx0 = stIdx - 1,
                        stationEntityId = stId,
                        terminalIdx0 = termIdx - 1,
                        term = term,
                    }
                end
            end
        end
    end
    return list
end

local function findRailPlatform1Based(sgId, stopStationIdx0, stopTerminalIdx0, termCache, s2cMap, conInfoCache)
    local terms = termCache and termCache[sgId] or nil
    if not terms then
        terms = getRailTerminalsForStationGroup(sgId, s2cMap, conInfoCache)
        if termCache then termCache[sgId] = terms end
    end
    for platIdx, t in ipairs(terms) do
        if t.stationIdx0 == stopStationIdx0 and t.terminalIdx0 == stopTerminalIdx0 then
            return platIdx
        end
    end
    return 0
end

-- Build set of all STATION_GROUP entity IDs that actually own RAIL tracks/platforms.
-- Uses streetConnectorSystem.getStation2ConstructionMap() (~100 station constructions total)
-- instead of iterating all map CONSTRUCTION entities (hundreds of thousands of assets/buildings!).
local function collectRailStationGroupSet()
    local railSet = {}
    local sgToConId = {}
    local s2cMap = getStation2ConstructionMapSafe()
    local conInfoCache = {}
    local seenStationIds = {}

    if s2cMap then
        for stId, conId in pairs(s2cMap) do
            if type(stId) == "number" and type(conId) == "number" and conId > 0 then
                seenStationIds[stId] = true
                local isRail = isStationEntityRail(stId, nil, s2cMap, conInfoCache)
                if isRail then
                    local okSg, sgId = pcall(function()
                        return api.engine.system.stationGroupSystem.getStationGroup(stId)
                    end)
                    if okSg and sgId and sgId > 0 then
                        railSet[sgId] = true
                        if not sgToConId[sgId] then
                            sgToConId[sgId] = conId
                        end
                    end
                end
            end
        end
    end

    -- Also check any non-construction STATION_GROUP (e.g. freestyle trackside stop),
    -- skipping stations already evaluated via s2cMap.
    pcall(function()
        api.engine.forEachEntityWithComponent(function(sgId)
            if railSet[sgId] then return end
            local sg = api.engine.getComponent(sgId, api.type.ComponentType.STATION_GROUP)
            if not sg or not sg.stations then return end
            for _, stId in ipairs(sg.stations) do
                if not seenStationIds[stId] then
                    local isRail, conId = isStationEntityRail(stId, nil, s2cMap, conInfoCache)
                    if isRail then
                        railSet[sgId] = true
                        if conId and not sgToConId[sgId] then
                            sgToConId[sgId] = conId
                        end
                        break
                    end
                end
            end
        end, api.type.ComponentType.STATION_GROUP)
    end)

    return railSet, sgToConId, s2cMap, conInfoCache
end

local function getFastNodePosition(entityId, sgToConId, conInfoCache)
    local conId = sgToConId and sgToConId[entityId] or nil
    if conId then
        local cinfo = getConstructionTrackInfo(conId, conInfoCache)
        if cinfo and cinfo.x ~= nil then
            return cinfo.x, cinfo.y, cinfo.z or 0
        end
    end
    local okBn, bn = pcall(function()
        return api.engine.getComponent(entityId, api.type.ComponentType.BASE_NODE)
    end)
    if okBn and bn and bn.position then
        return bn.position.x or bn.position[1], bn.position.y or bn.position[2], bn.position.z or bn.position[3] or 0
    end
    local okBv, bv = pcall(function()
        return api.engine.getComponent(entityId, api.type.ComponentType.BOUNDING_VOLUME)
    end)
    if okBv and bv and bv.bbox and bv.bbox.min and bv.bbox.max then
        local mn, mx = bv.bbox.min, bv.bbox.max
        if type(mn.x) == "number" and type(mx.x) == "number" then
            return (mn.x + mx.x) * 0.5, (mn.y + mx.y) * 0.5, ((mn.z or 0) + (mx.z or 0)) * 0.5
        end
    end
    return getEntityPosition(entityId)
end

local function inspectLineVehicles(lineId)
    local ok, vehs = pcall(function()
        return api.engine.system.transportVehicleSystem.getLineVehicles(lineId)
    end)
    if not ok or not vehs then
        return 0, false
    end
    local count = 0
    local allRail = true
    local railEnum = api.type.enum.Carrier.RAIL
    for _, vehId in pairs(vehs) do
        count = count + 1
        local tv = api.engine.getComponent(vehId, api.type.ComponentType.TRANSPORT_VEHICLE)
        if not tv or tv.carrier ~= railEnum then
            allRail = false
        end
    end
    return count, (count > 0 and allRail)
end

local function lineStopsTouchRail(lineId, railSet)
    local okComp, lineComp = pcall(function()
        return api.engine.getComponent(lineId, api.type.ComponentType.LINE)
    end)
    if okComp and lineComp and lineComp.stops then
        for _, st in ipairs(lineComp.stops) do
            if st.stationGroup and railSet[st.stationGroup] then
                return true, lineComp
            end
        end
    end
    return false, okComp and lineComp or nil
end

local function lineLooksLikeRail(lineId, railSet)
    local touchesRail, lineComp = lineStopsTouchRail(lineId, railSet)
    if touchesRail then return true, lineComp end
    local _, allRailVeh = inspectLineVehicles(lineId)
    return allRailVeh, lineComp
end

local function collectMapInfo()
    local okCheck, originValid = pcall(function()
        return api.engine.terrain.isValidCoordinate(api.type.Vec2f.new(0, 0))
    end)
    if not okCheck or not originValid then
        return {}
    end

    local function findEdge(dx, dy)
        local lo = 0
        local hi = 65536
        for _ = 1, 17 do
            local mid = math.floor((lo + hi) * 0.5)
            local valid = api.engine.terrain.isValidCoordinate(api.type.Vec2f.new(dx * mid, dy * mid))
            if valid then
                lo = mid
            else
                hi = mid
            end
        end
        return lo
    end

    local maxX = findEdge(1, 0)
    local minX = -findEdge(-1, 0)
    local maxY = findEdge(0, 1)
    local minY = -findEdge(0, -1)
    local widthM = maxX - minX
    local heightM = maxY - minY
    local aspect = (heightM > 0) and round3(widthM / heightM) or 1.0

    return {
        minX = minX,
        maxX = maxX,
        minY = minY,
        maxY = maxY,
        widthM = widthM,
        heightM = heightM,
        aspectRatio = aspect,
    }
end

-- ============================================================
-- Engine Thread: Static World Data (Rail Stations, Lines, Stops & Terminals)
-- ============================================================

-- A station group can span several buildings. Only a single, proven
-- construction is suitable for automatic grouping on the desktop.
local function stationMembership(s2c, cache)
    local groups, buildings, kinds = {}, {}, {}
    for st, con in pairs(s2c or {}) do
        if type(st) == "number" and type(con) == "number" and con > 0
            and isStationEntityRail(st, nil, s2c, cache) then
            local ok, sg = pcall(function() return api.engine.system.stationGroupSystem.getStationGroup(st) end)
            if ok and sg and sg > 0 then
                groups[con] = groups[con] or {}
                groups[con][sg] = true
                if buildings[sg] and buildings[sg] ~= con then buildings[sg] = 0
                else buildings[sg] = con end
                local kind = "unknown"
                pcall(function()
                    local comp = api.engine.getComponent(st, api.type.ComponentType.STATION)
                    if comp.cargo == true then kind = "cargo"
                    elseif comp.cargo == false then kind = "passenger" end
                end)
                if kinds[sg] and kinds[sg] ~= kind then kinds[sg] = "unknown"
                else kinds[sg] = kind end
            end
        end
    end
    return groups, buildings, kinds
end

function Profiler:buildEdgeToStationGroupMap()
    local s2c, cache = getStation2ConstructionMapSafe(), {}
    local groups, _, kinds = stationMembership(s2c, cache)
    local byEdge, byTerminal, shared = {}, {}, {}
    for conId, members in pairs(groups) do
        local ids = {}
        for sg in pairs(members) do ids[#ids+1] = sg end
        local function priority(id)
            if kinds[id] == "passenger" then return 0 end
            if kinds[id] == "cargo" then return 2 end
            local name = getEntityName(id) or ""
            if name:find("货场") or name:find("货运") then return 2 end
            return 1
        end
        table.sort(ids, function(a,b)
            local x,y = priority(a), priority(b)
            return x < y or (x == y and a < b)
        end)
        local ok, con = pcall(function()
            return api.engine.getComponent(conId, api.type.ComponentType.CONSTRUCTION)
        end)
        if ok and con and con.frozenEdges then
            local terminals, frozen, nodeAdj = {}, {}, {}
            for _, raw in ipairs(con.frozenEdges) do
                local eid = extractEdgeEntity(raw)
                if eid then
                    frozen[eid] = true
                    local be = api.engine.getComponent(eid, api.type.ComponentType.BASE_EDGE)
                    if be then
                        nodeAdj[be.node0] = nodeAdj[be.node0] or {}
                        nodeAdj[be.node1] = nodeAdj[be.node1] or {}
                        table.insert(nodeAdj[be.node0],eid)
                        table.insert(nodeAdj[be.node1],eid)
                    end
                end
            end
            if #ids > 1 then
                for _, sg in ipairs(ids) do
                    for _, desc in ipairs(getRailTerminalsForStationGroup(sg, s2c, cache)) do
                        local vn = desc.term and desc.term.vehicleNodeId
                        local node = vn and vn.entity
                        local eid = node and (frozen[node] and node or nil)
                        if not eid and nodeAdj[node] then
                            for _, candidate in ipairs(nodeAdj[node]) do
                                if frozen[candidate] then eid=candidate; break end
                            end
                        end
                        if eid then
                            if terminals[eid] and terminals[eid] ~= sg then terminals[eid] = 0
                            else terminals[eid] = sg end
                        end
                    end
                end
            end
            for _, edge in ipairs(con.frozenEdges) do
                local eid = extractEdgeEntity(edge)
                if eid then
                    byEdge[eid] = ids[1]
                    if #ids > 1 then
                        shared[eid] = members
                        byTerminal[eid] = terminals[eid]
                    end
                end
            end
        end
    end
    self.edgeToStationGroup, self.sharedRailEdges, self.terminalRailEdges = byEdge, shared, byTerminal
end

function Profiler:collectStaticWorldData(isAuto)
    local t0 = os.clock()
    -- Map size never changes after creation; compute only once per save
    local mapInfo = self.savedData.mapInfo
    if type(mapInfo) ~= "table" or not mapInfo.widthM or mapInfo.widthM <= 0 then
        mapInfo = collectMapInfo()
    end

    local nodes = {}
    local lineDetails = {}
    local autofillStations = {}
    local autofillLines = {}

    -- 1. Collect ONLY RAIL station groups via O(1) station->construction map (ZERO global CONSTRUCTION scan!)
    local railStationGroups, sgToConId, s2cMap, conInfoCache = collectRailStationGroupSet()
    local _, buildings, kinds = stationMembership(s2cMap, conInfoCache)
    local stCnt = 0
    for entityId, _ in pairs(railStationGroups) do
        local name = getEntityName(entityId)
        autofillStations[entityId] = name
        stCnt = stCnt + 1
        local x, y, z = getFastNodePosition(entityId, sgToConId, conInfoCache)
        if x then
            nodes[tostring(entityId)] = {
                id = entityId,
                constructionId = buildings[entityId] or 0,
                railKind = kinds[entityId] or "unknown",
                name = name,
                x = round2(x),
                y = round2(y),
                z = round2(z),
                isWaypoint = false,
            }
        end
    end

    -- 2. Collect RAIL lines, exporting stop stationGroupIds AND 1-based rail terminal numbers
    --    with per-stationGroup terminal cache (each rail station queried at most once!)
    local termCache = {}
    local lnCnt = 0
    local wpCnt = 0
    local totalLines = 0
    local okLines, allLineIds = pcall(function()
        return api.engine.system.lineSystem.getLines()
    end)
    if okLines and allLineIds then
        for _, lineId in pairs(allLineIds) do
            totalLines = totalLines + 1
            local isRail, lineComp = lineLooksLikeRail(lineId, railStationGroups)
            if isRail then
                local lineName = getEntityName(lineId)
                autofillLines[lineId] = lineName
                lnCnt = lnCnt + 1

                local stopIds = {}
                local termIds = {}
                if lineComp and lineComp.stops then
                    for _, st in ipairs(lineComp.stops) do
                        local sg = st.stationGroup
                        if sg then
                            stopIds[#stopIds + 1] = sg
                            local plat1 = 0
                            if railStationGroups[sg] then
                                plat1 = findRailPlatform1Based(
                                    sg, st.station or 0, st.terminal or 0,
                                    termCache, s2cMap, conInfoCache
                                )
                            end
                            termIds[#termIds + 1] = plat1

                            if not nodes[tostring(sg)] then
                                local x, y, z = getEntityPosition(sg)
                                if not x then
                                    x, y, z = getFastNodePosition(sg, sgToConId, conInfoCache)
                                end
                                if x then
                                    local wpName = getEntityName(sg)
                                    nodes[tostring(sg)] = {
                                        id = sg,
                                        name = wpName,
                                        x = round2(x),
                                        y = round2(y),
                                        z = round2(z or 0),
                                        isWaypoint = true,
                                    }
                                    if type(wpName) == "string" and wpName:match("^%s*#") then
                                        wpCnt = wpCnt + 1
                                    end
                                end
                            end
                        end
                    end
                end

                lineDetails[tostring(lineId)] = {
                    id = lineId,
                    name = lineName,
                    stops = stopIds,
                    terminals = termIds,
                }
            end
        end
    end

    -- 3. Collect ALL standalone '#'-prefixed waypoints/signals on the map directly,
    --    even if no rail line currently visits them.
    local ct = api.type and api.type.ComponentType or nil
    if ct and ct.NAME then
        local function hasComp(eid, compType)
            if not compType then return false end
            local ok, c = pcall(function()
                return api.engine.getComponent(eid, compType)
            end)
            return ok and (c ~= nil)
        end
        pcall(function()
            api.engine.forEachEntityWithComponent(function(entId)
                local key = tostring(entId)
                if nodes[key] then return end
                local okN, nc = pcall(function()
                    return api.engine.getComponent(entId, ct.NAME)
                end)
                if not okN or not nc or type(nc.name) ~= "string" then return end
                if not nc.name:match("^%s*#") then return end

                -- Exclude non-waypoint named entities (lines, vehicles, towns, constructions, edges)
                if hasComp(entId, ct.LINE)
                    or hasComp(entId, ct.TRANSPORT_VEHICLE)
                    or hasComp(entId, ct.TOWN)
                    or hasComp(entId, ct.CONSTRUCTION)
                    or hasComp(entId, ct.BASE_EDGE)
                then
                    return
                end

                local x, y, z = getEntityPosition(entId)
                if not x then
                    x, y, z = getFastNodePosition(entId, sgToConId, conInfoCache)
                end
                if x then
                    nodes[key] = {
                        id = entId,
                        name = nc.name,
                        x = round2(x),
                        y = round2(y),
                        z = round2(z or 0),
                        isWaypoint = true,
                    }
                    wpCnt = wpCnt + 1
                end
            end, ct.NAME)
        end)
    end

    local stConCount = 0
    if s2cMap then
        for _ in pairs(s2cMap) do stConCount = stConCount + 1 end
    end

    local changed = (not self.hasCollectedOnce)
        or (totalLines ~= self.lastLineCount)
        or (stConCount ~= self.lastStationConCount)
        or (wpCnt ~= self.lastWaypointCount)

    self.savedData.version = 4
    self.savedData.mapInfo = mapInfo
    self.savedData.stations = autofillStations
    self.savedData.lines = autofillLines
    self.savedData.nodes = nodes
    self.savedData.lineDetails = lineDetails
    self.savedData.stationsLinesGen = makeNextGen(self.savedData.stationsLinesGen)
    self.savedData.stationsSyncedGen = 0
    self.savedData.stationsSyncedAt = ""
    self.savedData.linesSyncedGen = 0
    self.savedData.linesSyncedAt = ""
    self.savedData.stationsLinesClearedByUser = false
    bumpCacheMetaRev()

    self.lastLineCount = totalLines
    self.lastStationConCount = stConCount
    self.lastWaypointCount = wpCnt
    self.hasCollectedOnce = true

    local t1 = os.clock()
    self.lastAutoCollectClock = t1
    self.lastQuickCheckClock = t1

    if (not isAuto) or changed then
        print(string.format("[RailProfiler] Collected %d rail stations, %d # waypoints, %d rail lines, map=%dx%dm (%.1f ms).",
            stCnt, wpCnt, lnCnt, mapInfo.widthM or 0, mapInfo.heightM or 0, (t1 - t0) * 1000.0))
    end
end

-- ============================================================
-- Engine Thread: Integrated Station Yard & Throat Structure Scanner
-- ============================================================

local function buildTrackSpeedCache()
    local cache = {}
    pcall(function()
        local rep = api.res.trackTypeRep
        if not rep or not rep.getAll then return end
        local all = rep.getAll()
        for idx, _ in pairs(all) do
            local ok, tt = pcall(function() return rep.get(idx) end)
            if ok and tt and type(tt.speedLimit) == "number" then
                cache[idx] = round1(tt.speedLimit * 3.6)
            end
        end
    end)
    return cache
end

local function inspectEdgeObjects(be)
    local sigMask = 0
    local hasWaypoint = false
    if not be or not be.objects then return 0, false end

    local eot = api.type and api.type.enum and api.type.enum.EdgeObjectType or nil
    local SIG_FWD = eot and eot.SIGNAL_FWD or 0
    local SIG_BWD = eot and eot.SIGNAL_BWD or 1
    local WP_FWD  = eot and eot.WAYPOINT_FWD or 2
    local WP_BWD  = eot and eot.WAYPOINT_BWD or 3

    for _, obj in ipairs(be.objects) do
        local otype = nil
        if type(obj) == "table" then
            otype = obj[2]
            if otype == nil then otype = obj.type end
        end
        if otype == SIG_FWD then
            if sigMask % 2 == 0 then sigMask = sigMask + 1 end
        elseif otype == SIG_BWD then
            if math.floor(sigMask / 2) % 2 == 0 then sigMask = sigMask + 2 end
        elseif otype == WP_FWD or otype == WP_BWD then
            hasWaypoint = true
        elseif otype ~= nil then
            local oid = (type(obj) == "table") and (obj[1] or obj.entity) or nil
            if oid then
                local okSig, sc = pcall(function()
                    return api.engine.getComponent(oid, api.type.ComponentType.SIGNAL_LIST)
                end)
                if okSig and sc then
                    if sigMask % 2 == 0 then sigMask = sigMask + 1 end
                end
            end
        end
    end
    return sigMask, hasWaypoint
end

function Profiler:scanAllStationStructures(throatRadiusM)
    throatRadiusM = tonumber(throatRadiusM) or 600
    if throatRadiusM < 150 then throatRadiusM = 150 end
    if throatRadiusM > 1500 then throatRadiusM = 1500 end

    local trackSpeedCache = buildTrackSpeedCache()
    local gNodes = {}
    local gEdges = {}
    local nodeAdj = {}

    local function ensureNode(nid)
        if gNodes[nid] then return gNodes[nid] end
        local ok, bn = pcall(function()
            return api.engine.getComponent(nid, api.type.ComponentType.BASE_NODE)
        end)
        if not ok or not bn or not bn.position then return nil end
        local pos = bn.position
        local node = {
            id = nid,
            x = round2(pos.x or pos[1] or 0),
            y = round2(pos.y or pos[2] or 0),
            z = round2(pos.z or pos[3] or 0),
            slip = (bn.doubleSlipSwitch == true),
        }
        gNodes[nid] = node
        nodeAdj[nid] = {}
        return node
    end

    pcall(function()
        api.engine.forEachEntityWithComponent(function(edgeId)
            local be = api.engine.getComponent(edgeId, api.type.ComponentType.BASE_EDGE)
            local bet = api.engine.getComponent(edgeId, api.type.ComponentType.BASE_EDGE_TRACK)
            if not be or not bet then return end
            local n0 = ensureNode(be.node0)
            local n1 = ensureNode(be.node1)
            if not n0 or not n1 then return end

            local t0 = be.tangent0 or { x = 0, y = 0, z = 0 }
            local t1 = be.tangent1 or { x = 0, y = 0, z = 0 }
            local spd = trackSpeedCache[bet.trackType] or 0
            local sigMask, hasWp = inspectEdgeObjects(be)
            local len = dist2D(n0.x, n0.y, n1.x, n1.y)

            gEdges[edgeId] = {
                id = edgeId,
                n0 = be.node0,
                n1 = be.node1,
                t0x = round2(t0.x or t0[1] or 0),
                t0y = round2(t0.y or t0[2] or 0),
                t1x = round2(t1.x or t1[1] or 0),
                t1y = round2(t1.y or t1[2] or 0),
                spd = spd,
                cat = (bet.catenary == true),
                sig = sigMask,
                wp = hasWp,
                len = len,
            }
            table.insert(nodeAdj[be.node0], edgeId)
            table.insert(nodeAdj[be.node1], edgeId)
        end, api.type.ComponentType.BASE_EDGE_TRACK)
    end)

    local stationInfo = {}
    local edgeToStation = {}
    local s2cMap = getStation2ConstructionMapSafe()
    local conInfoCache = {}
    local processedCons = {}

    local function registerRailStationCon(stId, conId)
        if not conId or conId <= 0 then return end
        local isRailSub = isStationEntityRail(stId, nil, s2cMap, conInfoCache)
        if not isRailSub then return end
        local trackEdges = processedCons[conId]
        if trackEdges == nil then
            trackEdges = {}
            local okCon, con = pcall(function()
                return api.engine.getComponent(conId, api.type.ComponentType.CONSTRUCTION)
            end)
            if okCon and con and con.frozenEdges then
                for _, rawEid in ipairs(con.frozenEdges) do
                    local eid = (type(rawEid) == "table" and rawEid.entity) or rawEid
                    if eid and gEdges[eid] then
                        table.insert(trackEdges, eid)
                    end
                end
            end
            processedCons[conId] = trackEdges
        end
        if #trackEdges > 0 then
            local okSg, sgId = pcall(function()
                return api.engine.system.stationGroupSystem.getStationGroup(stId)
            end)
            if okSg and sgId and sgId > 0 then
                if not stationInfo[sgId] then
                    stationInfo[sgId] = {
                        id = sgId,
                        name = getEntityName(sgId),
                        frozenEdges = {},
                    }
                end
                local info = stationInfo[sgId]
                for _, eid in ipairs(trackEdges) do
                    info.frozenEdges[eid] = true
                    edgeToStation[eid] = sgId
                end
            end
        end
    end

    if s2cMap then
        for stId, conId in pairs(s2cMap) do
            if type(stId) == "number" and type(conId) == "number" and conId > 0 then
                registerRailStationCon(stId, conId)
            end
        end
    else
        pcall(function()
            api.engine.forEachEntityWithComponent(function(sgId)
                local sg = api.engine.getComponent(sgId, api.type.ComponentType.STATION_GROUP)
                if not sg or not sg.stations then return end
                for _, stId in ipairs(sg.stations) do
                    local okC, cid = pcall(function()
                        return api.engine.system.streetConnectorSystem.getConstructionEntityForStation(stId)
                    end)
                    if okC and cid and cid > 0 then
                        registerRailStationCon(stId, cid)
                    end
                end
            end, api.type.ComponentType.STATION_GROUP)
        end)
    end

    local outStations = {}
    local totalStations = 0
    local totalEdges = 0
    local totalSwitches = 0

    for sgId, info in pairs(stationInfo) do
        -- 1. Map unified 1-based RAIL terminal indices -> frozen track edges
        local edgePlatform = {}
        local railTerms = getRailTerminalsForStationGroup(sgId, s2cMap, conInfoCache)
        local platformCount = #railTerms

        for platIdx, tDesc in ipairs(railTerms) do
            local term = tDesc.term
            local matchedEdgeId = nil
            local vn = term and term.vehicleNodeId or nil
            if vn and vn.entity then
                if info.frozenEdges[vn.entity] then
                    matchedEdgeId = vn.entity
                elseif nodeAdj[vn.entity] then
                    for _, candEid in ipairs(nodeAdj[vn.entity]) do
                        if info.frozenEdges[candEid] then
                            matchedEdgeId = candEid
                            break
                        end
                    end
                end
                if not matchedEdgeId then
                    local px, py = nil, nil
                    if gNodes[vn.entity] then
                        px, py = gNodes[vn.entity].x, gNodes[vn.entity].y
                    else
                        local okBn, bn = pcall(function()
                            return api.engine.getComponent(vn.entity, api.type.ComponentType.BASE_NODE)
                        end)
                        if okBn and bn and bn.position then
                            px = bn.position.x or bn.position[1]
                            py = bn.position.y or bn.position[2]
                        end
                    end
                    if not px then
                        local okTn, tn = pcall(function()
                            return api.engine.getComponent(vn.entity, api.type.ComponentType.TRANSPORT_NETWORK)
                        end)
                        if okTn and tn and tn.edges then
                            local targetIdx = vn.index
                            for _, te in ipairs(tn.edges) do
                                if te.conns and te.conns[1] and te.conns[1].index == targetIdx
                                    and te.geometry and te.geometry.params and te.geometry.params.pos then
                                    local p = te.geometry.params.pos[1]
                                    if p then px, py = p.x or p[1], p.y or p[2]; break end
                                elseif te.conns and te.conns[2] and te.conns[2].index == targetIdx
                                    and te.geometry and te.geometry.params and te.geometry.params.pos then
                                    local p = te.geometry.params.pos[2]
                                    if p then px, py = p.x or p[1], p.y or p[2]; break end
                                end
                            end
                        end
                    end
                    if px and py then
                        local bestD = 12.0
                        for eid, _ in pairs(info.frozenEdges) do
                            local e = gEdges[eid]
                            local a = gNodes[e.n0]
                            local b = gNodes[e.n1]
                            local d = distPointToSeg2D(px, py, a.x, a.y, b.x, b.y)
                            if d < bestD then
                                bestD = d
                                matchedEdgeId = eid
                            end
                        end
                    end
                end
            end
            if matchedEdgeId and not edgePlatform[matchedEdgeId] then
                edgePlatform[matchedEdgeId] = platIdx
            end
        end

        -- Propagate platformIdx along degree-2 frozen edges inside the same station
        local changed = true
        while changed do
            changed = false
            for eid, pf in pairs(edgePlatform) do
                local e = gEdges[eid]
                for _, nid in ipairs({ e.n0, e.n1 }) do
                    local adj = nodeAdj[nid]
                    if adj and #adj == 2 then
                        local otherEid = (adj[1] == eid) and adj[2] or adj[1]
                        if info.frozenEdges[otherEid] and not edgePlatform[otherEid] then
                            edgePlatform[otherEid] = pf
                            changed = true
                        end
                    end
                end
            end
        end

        -- 2. Station centroid & boundary nodes
        local sumX, sumY, sumZ, cntN = 0, 0, 0, 0
        local stationNodeSet = {}
        local stationNodesList = {}
        for eid, _ in pairs(info.frozenEdges) do
            local e = gEdges[eid]
            for _, nid in ipairs({ e.n0, e.n1 }) do
                if not stationNodeSet[nid] then
                    stationNodeSet[nid] = true
                    table.insert(stationNodesList, nid)
                    local nd = gNodes[nid]
                    sumX = sumX + nd.x
                    sumY = sumY + nd.y
                    sumZ = sumZ + nd.z
                    cntN = cntN + 1
                end
            end
        end

        if cntN > 0 then
            local cx = round2(sumX / cntN)
            local cy = round2(sumY / cntN)
            local cz = round2(sumZ / cntN)

            local function minDistToStation(x, y)
                local best = 1e9
                for _, nid in ipairs(stationNodesList) do
                    local nd = gNodes[nid]
                    local d = dist2D(x, y, nd.x, nd.y)
                    if d < best then best = d end
                end
                return best
            end

            -- 3. Bounded BFS outward to capture throat
            local localEdgeSet = {}
            local localNodeSet = {}
            for eid, _ in pairs(info.frozenEdges) do
                localEdgeSet[eid] = true
                local e = gEdges[eid]
                localNodeSet[e.n0] = true
                localNodeSet[e.n1] = true
            end

            local queue = {}
            local visitedNodeDist = {}
            for _, nid in ipairs(stationNodesList) do
                visitedNodeDist[nid] = 0
                for _, eid in ipairs(nodeAdj[nid]) do
                    if not info.frozenEdges[eid] then
                        table.insert(queue, { nid = nid, dist = 0, tail = 0 })
                        break
                    end
                end
            end

            local qHead = 1
            local maxTailAfterSwitchM = 160.0
            while qHead <= #queue do
                local cur = queue[qHead]
                qHead = qHead + 1
                local adj = nodeAdj[cur.nid]
                local isSwitch = (#adj >= 3)
                for _, eid in ipairs(adj) do
                    if not localEdgeSet[eid] then
                        local e = gEdges[eid]
                        local otherSg = edgeToStation[eid]
                        if not (otherSg and otherSg ~= sgId) then
                            local nextNid = (e.n0 == cur.nid) and e.n1 or e.n0
                            local nextNode = gNodes[nextNid]
                            local dStation = minDistToStation(nextNode.x, nextNode.y)
                            local nextDist = cur.dist + e.len
                            local nextTail = isSwitch and 0 or (cur.tail + e.len)
                            if dStation <= throatRadiusM and nextDist <= throatRadiusM * 1.35 then
                                localEdgeSet[eid] = true
                                localNodeSet[nextNid] = true
                                local nextAdj = nodeAdj[nextNid]
                                if #nextAdj >= 3 then nextTail = 0 end
                                if nextTail <= maxTailAfterSwitchM then
                                    local prevBest = visitedNodeDist[nextNid]
                                    if not prevBest or nextDist < prevBest - 1.0 then
                                        visitedNodeDist[nextNid] = nextDist
                                        table.insert(queue, { nid = nextNid, dist = nextDist, tail = nextTail })
                                    end
                                end
                            end
                        end
                    end
                end
            end

            -- 4. Identify throat boundary exits -> nearest neighbor rail station
            local exits = {}
            for nid, _ in pairs(localNodeSet) do
                if not stationNodeSet[nid] then
                    local outEdges = {}
                    for _, eid in ipairs(nodeAdj[nid]) do
                        if not localEdgeSet[eid] then
                            table.insert(outEdges, eid)
                        end
                    end
                    if #outEdges > 0 then
                        local toSgId = 0
                        local toSgName = ""
                        local toDist = 0
                        local seen = { [nid] = true }
                        local bq = {}
                        local bh = 1
                        for _, oe in ipairs(outEdges) do
                            local osg = edgeToStation[oe]
                            if osg and osg ~= sgId then
                                toSgId = osg
                                toSgName = stationInfo[osg] and stationInfo[osg].name or tostring(osg)
                                toDist = 0
                                break
                            end
                            local e = gEdges[oe]
                            local nxt = (e.n0 == nid) and e.n1 or e.n0
                            if not localNodeSet[nxt] and not seen[nxt] then
                                seen[nxt] = true
                                table.insert(bq, { nid = nxt, d = e.len, hops = 1 })
                            end
                        end
                        while toSgId == 0 and bh <= #bq and bh <= 300 do
                            local item = bq[bh]
                            bh = bh + 1
                            if item.hops <= 180 then
                                for _, eid in ipairs(nodeAdj[item.nid]) do
                                    local osg = edgeToStation[eid]
                                    if osg and osg ~= sgId then
                                        toSgId = osg
                                        toSgName = stationInfo[osg] and stationInfo[osg].name or tostring(osg)
                                        toDist = round1(item.d)
                                        break
                                    end
                                    local e = gEdges[eid]
                                    local nxt = (e.n0 == item.nid) and e.n1 or e.n0
                                    if not seen[nxt] and not localNodeSet[nxt] then
                                        seen[nxt] = true
                                        table.insert(bq, { nid = nxt, d = item.d + e.len, hops = item.hops + 1 })
                                    end
                                end
                            end
                        end
                        table.insert(exits, {
                            nodeId = nid,
                            toStationId = toSgId,
                            toStationName = toSgName,
                            distM = toDist,
                        })
                    end
                end
            end

            -- 5. Serialize compact CSV strings
            local nodeRows = {}
            local swCount = 0
            for nid, _ in pairs(localNodeSet) do
                local nd = gNodes[nid]
                local deg = #(nodeAdj[nid] or {})
                if deg >= 3 then swCount = swCount + 1 end
                nodeRows[#nodeRows + 1] = string.format(
                    "%d,%.2f,%.2f,%.2f,%d,%d",
                    nd.id, nd.x, nd.y, nd.z, deg, nd.slip and 1 or 0
                )
            end

            local edgeRows = {}
            for eid, _ in pairs(localEdgeSet) do
                local e = gEdges[eid]
                edgeRows[#edgeRows + 1] = string.format(
                    "%d,%d,%d,%.2f,%.2f,%.2f,%.2f,%.1f,%d,%d,%d,%d,%d",
                    e.id, e.n0, e.n1, e.t0x, e.t0y, e.t1x, e.t1y,
                    e.spd, e.cat and 1 or 0,
                    info.frozenEdges[eid] and 1 or 0,
                    edgePlatform[eid] or 0,
                    e.sig, e.wp and 1 or 0
                )
            end

            local exitRows = {}
            for _, ex in ipairs(exits) do
                local safeName = tostring(ex.toStationName or ""):gsub("[\r\n,]", " ")
                exitRows[#exitRows + 1] = string.format(
                    "%d,%d,%.1f,%s",
                    ex.nodeId, ex.toStationId, ex.distM, safeName
                )
            end

            outStations[tostring(sgId)] = {
                id = sgId,
                name = info.name,
                x = cx,
                y = cy,
                z = cz,
                platformCount = platformCount,
                switchCount = swCount,
                edgeCount = #edgeRows,
                nodesCsv = table.concat(nodeRows, "\n"),
                edgesCsv = table.concat(edgeRows, "\n"),
                exitsCsv = table.concat(exitRows, "\n"),
            }
            totalStations = totalStations + 1
            totalEdges = totalEdges + #edgeRows
            totalSwitches = totalSwitches + swCount
        end
    end

    self.savedData.stationStructures = {
        version = 2,
        throatRadiusM = throatRadiusM,
        stations = outStations,
    }
    self.savedData.stationStructuresGen = makeNextGen(self.savedData.stationStructuresGen)
    self.savedData.stationStructuresSyncedGen = 0
    self.savedData.stationStructuresSyncedAt = ""
    self.savedData.lastYardClearedAt = ""
    if type(self.savedData.mapInfo) ~= "table" or not self.savedData.mapInfo.widthM or self.savedData.mapInfo.widthM <= 0 then
        self.savedData.mapInfo = collectMapInfo()
    end
    bumpCacheMetaRev()

    print(string.format("[RailProfiler] Station scan done: %d stations, %d edges, %d switches (radius=%dm).",
        totalStations, totalEdges, totalSwitches, throatRadiusM))
    return totalStations, totalEdges, totalSwitches
end

-- ============================================================
-- Engine Thread: Trajectory Recording
-- ============================================================

local function cleanModelName(rawName, fileName)
    if type(rawName) == "string" and rawName ~= "" then
        return rawName
    end
    if type(fileName) == "string" and fileName ~= "" then
        return fileName:match("([^/\\]+)%.mdl$") or fileName:match("([^/\\]+)$") or fileName
    end
    return ""
end

local function getModelDisplayInfoByIdOrFile(modelId, fileName)
    local displayName = ""
    local hasEngine = false
    local isMultiUnit = false
    pcall(function()
        local repId = nil
        if type(modelId) == "number" and modelId >= 0 then
            repId = modelId
        elseif type(fileName) == "string" and fileName ~= "" then
            repId = api.res.modelRep.find(fileName)
        end
        if repId and repId >= 0 then
            local mdl = api.res.modelRep.get(repId)
            if mdl and mdl.metadata then
                if mdl.metadata.description and type(mdl.metadata.description.name) == "string"
                    and mdl.metadata.description.name ~= "" then
                    displayName = mdl.metadata.description.name
                end
                if mdl.metadata.railVehicle then
                    local rv = mdl.metadata.railVehicle
                    if rv.engines and #rv.engines > 0 then
                        hasEngine = true
                    end
                end
                if mdl.metadata.transportVehicle and mdl.metadata.transportVehicle.multipleUnitOnly == true then
                    isMultiUnit = true
                end
            end
            if displayName == "" and api.res.modelRep.getName then
                local okN, nStr = pcall(function() return api.res.modelRep.getName(repId) end)
                if okN and type(nStr) == "string" and nStr ~= "" then
                    fileName = nStr
                end
            end
        end
    end)
    displayName = cleanModelName(displayName, fileName)
    return displayName, hasEngine, isMultiUnit
end

local function extractVehiclePartsList(vehId, tv)
    local parts = {}
    pcall(function()
        if tv and tv.config and tv.config.vehicles and #tv.config.vehicles > 0 then
            for i = 1, #tv.config.vehicles do
                local v = tv.config.vehicles[i]
                local p = (v and v.part) or v
                local mid = (p and p.modelId) or (v and v.modelId)
                local fn = (p and p.fileName) or (v and v.fileName)
                if mid ~= nil or fn ~= nil then
                    parts[#parts + 1] = { modelId = mid, fileName = fn }
                end
            end
        end
    end)
    if #parts > 0 then return parts end

    pcall(function()
        local ent = game.interface.getEntity(vehId)
        if ent and ent.vehicles and #ent.vehicles > 0 then
            for i = 1, #ent.vehicles do
                local v = ent.vehicles[i]
                if v and (v.fileName or v.modelId) then
                    parts[#parts + 1] = { modelId = v.modelId, fileName = v.fileName }
                end
            end
        end
    end)
    return parts
end

local function getVehicleConsistMeta(vehId, tv)
    local topSpeedKmh = 0
    local rulerCarName = ""
    pcall(function()
        local list = extractVehiclePartsList(vehId, tv)
        local count = #list
        if count == 0 then return end

        local name1, _, mu1 = getModelDisplayInfoByIdOrFile(list[1].modelId, list[1].fileName)
        if count == 1 then
            rulerCarName = name1
            return
        end

        local name2, _, mu2 = getModelDisplayInfoByIdOrFile(list[2].modelId, list[2].fileName)
        local poweredCount = 0
        for idx = 1, math.min(count, 8) do
            local _, hasEng, _ = getModelDisplayInfoByIdOrFile(list[idx].modelId, list[idx].fileName)
            if hasEng then poweredCount = poweredCount + 1 end
        end

        local isEMU = mu1 or mu2 or (poweredCount >= 2)
        if isEMU then
            rulerCarName = (name1 ~= "") and name1 or name2
        else
            local picked = ""
            for idx = 2, count do
                local n, hasEng, _ = getModelDisplayInfoByIdOrFile(list[idx].modelId, list[idx].fileName)
                if (not hasEng) and n ~= "" then
                    picked = n
                    break
                end
            end
            rulerCarName = (picked ~= "") and picked or ((name2 ~= "") and name2 or name1)
        end
    end)
    return topSpeedKmh, rulerCarName
end

function Profiler:startRecording(param)
    if type(self.savedData.mapInfo) ~= "table" or not self.savedData.mapInfo.widthM or self.savedData.mapInfo.widthM <= 0 then
        self.savedData.mapInfo = collectMapInfo()
    end
    self:buildEdgeToStationGroupMap()

    self.selectedLineSet = {}
    local lineCount = 0
    if param and param.lineIds then
        for _, lid in ipairs(param.lineIds) do
            self.selectedLineSet[tonumber(lid)] = true
            lineCount = lineCount + 1
        end
    end
    if lineCount == 0 then return end

    local tNow = getGameTimeSec()
    self.savedData.sessionSeq = (tonumber(self.savedData.sessionSeq) or 0) + 1
    self.activeSession = {
        uid = "s_" .. tostring(os.time() or 0) .. "_" .. tostring(self.savedData.sessionSeq),
        startTimeSec = round3(tNow),
        endTimeSec = round3(tNow),
        synced = false,
        syncedAt = "",
        vehicles = {},
    }
    self.lastSampleTimeSec = -1.0
    self.isRecording = true
    print("[RailProfiler] Recording STARTED on " .. tostring(lineCount) .. " line(s) at t=" .. tostring(round2(tNow)) .. "s")
end

function Profiler:addRecordingLines(param)
    if not self.isRecording or not self.activeSession then return end
    self:buildEdgeToStationGroupMap()
    local added = 0
    if param and param.lineIds then
        for _, lid in ipairs(param.lineIds) do
            local nLid = tonumber(lid)
            if nLid and not self.selectedLineSet[nLid] then
                self.selectedLineSet[nLid] = true
                added = added + 1
            end
        end
    end
    if added > 0 then
        print("[RailProfiler] Appended " .. tostring(added) .. " line(s) to active recording.")
    end
end

function Profiler:stopRecording()
    if not self.isRecording or not self.activeSession then return end
    self.isRecording = false
    self.activeSession.endTimeSec = round3(getGameTimeSec())
    self.activeSession.synced = false
    self.activeSession.syncedAt = ""

    for _, vdata in pairs(self.activeSession.vehicles) do
        local rows = vdata.rows or {}
        vdata.sampleCount = #rows
        vdata.csv = table.concat(rows, "\n")
        vdata.rows = nil
        vdata.lastState = nil
        vdata.lastDoors = nil
        vdata.lastStopIdx = nil
        vdata.lastLineId = nil
        vdata.lastInSG = nil
        vdata.lastStopGroup = nil
        vdata.lastTrackGroup = nil
    end

    self.savedData.version = 4
    self.savedData.sessions[#self.savedData.sessions + 1] = self.activeSession
    self.savedData.lastSessionsClearedAt = ""
    self.activeSession = nil
    self:collectStaticWorldData(false)
    bumpCacheMetaRev()
    print("[RailProfiler] Recording STOPPED. Session #" .. tostring(#self.savedData.sessions) .. " committed.")
end

function Profiler:deleteSession(index1Based)
    local idx = tonumber(index1Based)
    local list = self.savedData.sessions
    if type(list) == "table" and idx and idx >= 1 and idx <= #list then
        table.remove(list, idx)
        bumpCacheMetaRev()
        print("[RailProfiler] Deleted recording session #" .. tostring(idx) .. ". Remaining: " .. tostring(#list))
    end
end

function Profiler:clearCache()
    self.isRecording = false
    self.activeSession = nil
    self.savedData.sessions = {}
    self.savedData.lastSessionsClearedAt = ""
    bumpCacheMetaRev()
    print("[RailProfiler] Recording sessions cache CLEARED.")
end

function Profiler:clearStationsLinesCache()
    self.savedData.stations = {}
    self.savedData.lines = {}
    self.savedData.nodes = {}
    self.savedData.lineDetails = {}
    self.savedData.stationsLinesGen = 0
    self.savedData.stationsSyncedGen = 0
    self.savedData.stationsSyncedAt = ""
    self.savedData.linesSyncedGen = 0
    self.savedData.linesSyncedAt = ""
    self.savedData.stationsLinesClearedByUser = true
    bumpCacheMetaRev()
    print("[RailProfiler] Stations & lines cache CLEARED.")
end

function Profiler:clearStationCache()
    self.savedData.stationStructures = {
        version = 2,
        throatRadiusM = (self.savedData.stationStructures and self.savedData.stationStructures.throatRadiusM) or 600,
        stations = {},
    }
    self.savedData.stationStructuresGen = 0
    self.savedData.stationStructuresSyncedGen = 0
    self.savedData.stationStructuresSyncedAt = ""
    self.savedData.lastYardClearedAt = ""
    bumpCacheMetaRev()
    print("[RailProfiler] Station structures cache CLEARED.")
end

function Profiler:markLinesImported(keys)
    local doneSet = {}
    local importedCount = 0
    if type(keys) == "table" then
        for _, k in ipairs(keys) do
            doneSet[tostring(k)] = true
            importedCount = importedCount + 1
        end
    end
    local remaining = {}
    for _, item in ipairs(self.savedData.pendingLineImports or {}) do
        if not doneSet[tostring(item.key or "")] then
            remaining[#remaining + 1] = item
        end
    end
    self.savedData.pendingLineImports = remaining
    self.savedData.pendingImportRevision = (tonumber(self.savedData.pendingImportRevision) or 0) + 1
    if #remaining == 0 then
        self.savedData.pendingImportClearedByImport = true
        self.savedData.pendingImportLastImportedCount = importedCount
    end
    self:collectStaticWorldData(false)
    bumpCacheMetaRev()
    print("[RailProfiler] Marked imported lines done. Remaining pending: " .. tostring(#remaining))
end

function Profiler:clearPendingImports()
    self.savedData.pendingLineImports = {}
    self.savedData.pendingImportRevision = (tonumber(self.savedData.pendingImportRevision) or 0) + 1
    self.savedData.pendingImportClearedByImport = false
    self.savedData.pendingImportLastImportedCount = 0
    bumpCacheMetaRev()
    print("[RailProfiler] Cleared all pending line imports.")
end

function Profiler:sampleSelectedLines()
    local tNow = getGameTimeSec()
    if self.lastSampleTimeSec >= 0 and (tNow - self.lastSampleTimeSec) < self.sampleIntervalSec then
        return
    end
    self.lastSampleTimeSec = tNow

    local railCarrier = api.type.enum.Carrier.RAIL
    local cargoMapFetched = false
    local vehicle2cargoMap = nil
    local function getVehicleTotalLoad(vid)
        if not cargoMapFetched then
            cargoMapFetched = true
            local okM, m = pcall(function()
                return api.engine.system.simEntityAtVehicleSystem.getVehicle2Cargo2SimEntitesMap()
            end)
            if okM and type(m) == "table" then
                vehicle2cargoMap = m
            end
        end
        if not vehicle2cargoMap then return 0 end
        local vc = vehicle2cargoMap[vid]
        if not vc then return 0 end
        local total = 0
        for _, list in pairs(vc) do
            if type(list) == "table" or type(list) == "userdata" then
                local okL, n = pcall(function() return #list end)
                if okL and type(n) == "number" then total = total + n end
            end
        end
        return total
    end

    for lineId, _ in pairs(self.selectedLineSet) do
        local okV, vehList = pcall(function()
            return api.engine.system.transportVehicleSystem.getLineVehicles(lineId)
        end)
        if okV and vehList then
            for _, vehId in pairs(vehList) do
                local tv = api.engine.getComponent(vehId, api.type.ComponentType.TRANSPORT_VEHICLE)
                if tv and tv.carrier == railCarrier then
                    local key = tostring(vehId)
                    local vEntry = self.activeSession.vehicles[key]
                    if not vEntry then
                        local _, firstCoach = getVehicleConsistMeta(vehId, tv)
                        vEntry = {
                            id = vehId,
                            name = getEntityName(vehId),
                            firstCoach = firstCoach,
                            lineId = lineId,
                            rows = {},
                            lastState = nil,
                            lastDoors = nil,
                            lastStopIdx = nil,
                            lastLineId = nil,
                            lastInSG = nil,
                            lastStopGroup = nil,
                            lastTrackGroup = nil,
                            lastDoorDirty = nil,
                            stopInitialLoad = nil,
                            stopDirty = false,
                        }
                        self.activeSession.vehicles[key] = vEntry
                    end

                    local x, y, z = getEntityPosition(vehId)
                    if x then
                        local speedMs = getVehicleSpeedMs(vehId)
                        local st = tv.state or 0
                        local doors = 0
                        if tv.doorsOpen == true then
                            doors = 1
                        elseif tv.doorsOpen == nil and tv.timeUntilCloseDoors and tv.timeUntilCloseDoors > 0 then
                            doors = 1
                        end
                        local stopIdx = tv.stopIndex or 0
                        local edgeEntity = getVehicleCurrentEdgeEntity(vehId) or 0
                        local inSG = (edgeEntity ~= 0 and self.edgeToStationGroup[edgeEntity]) or 0
                        local trackGroup = (edgeEntity ~= 0 and self.terminalRailEdges
                            and self.terminalRailEdges[edgeEntity]) or 0

                        -- Keep the building marker stable through the whole visit.
                        -- The desktop resolves the visit once, including both approaches.
                        local members = self.sharedRailEdges and self.sharedRailEdges[edgeEntity]
                        local stopGroup = 0
                        if members and st == 2 then
                            local ok, sg = pcall(function()
                                local line = api.engine.getComponent(lineId, api.type.ComponentType.LINE)
                                return line.stops[stopIdx + 1].stationGroup
                            end)
                            if ok and members[sg] then stopGroup = sg end
                        end

                        -- Mark AT_TERMINAL stops as dirty for door-open animation measurement when
                        -- passengers/cargo board/alight or Timetables holds the vehicle (manualDeparture).
                        local doorDirty = 0
                        if st == 2 then
                            local curLoad = getVehicleTotalLoad(vehId)
                            local isHeld = (tv.manualDeparture == true)
                            if vEntry.lastState ~= 2 then
                                vEntry.stopInitialLoad = curLoad
                                vEntry.stopDirty = isHeld
                            else
                                if isHeld or (vEntry.stopInitialLoad ~= nil and curLoad ~= vEntry.stopInitialLoad) then
                                    vEntry.stopDirty = true
                                end
                            end
                            if vEntry.stopDirty then doorDirty = 1 end
                        else
                            vEntry.stopInitialLoad = nil
                            vEntry.stopDirty = false
                        end

                        local skipRedundant = (st == 2)
                            and (vEntry.lastState == 2)
                            and (vEntry.lastDoors == doors)
                            and (vEntry.lastStopIdx == stopIdx)
                            and (vEntry.lastLineId == lineId)
                            and (vEntry.lastInSG == inSG)
                            and (vEntry.lastStopGroup == stopGroup)
                            and (vEntry.lastTrackGroup == trackGroup)
                            and (vEntry.lastDoorDirty == doorDirty)
                            and (speedMs >= 0 and speedMs < 0.01)

                        if not skipRedundant then
                            if doorDirty == 1 then
                                vEntry.rows[#vEntry.rows + 1] = string.format(
                                    "%.2f,%.2f,%.2f,%.2f,%.3f,%d,%d,%d,%d,%d,%d,1",
                                    round3(tNow), round2(x), round2(y), round2(z),
                                    round3(speedMs), st, doors, stopIdx, lineId, inSG, edgeEntity
                                )
                            else
                                vEntry.rows[#vEntry.rows + 1] = string.format(
                                    "%.2f,%.2f,%.2f,%.2f,%.3f,%d,%d,%d,%d,%d,%d",
                                    round3(tNow), round2(x), round2(y), round2(z),
                                    round3(speedMs), st, doors, stopIdx, lineId, inSG, edgeEntity
                                )
                            end
                            if members then
                                local last = #vEntry.rows
                                vEntry.rows[last] = vEntry.rows[last] .. (doorDirty == 1 and "," or ",0,")
                                    .. tostring(stopGroup) .. "," .. tostring(trackGroup)
                            end
                            vEntry.lastState = st
                            vEntry.lastDoors = doors
                            vEntry.lastStopIdx = stopIdx
                            vEntry.lastLineId = lineId
                            vEntry.lastInSG = inSG
                            vEntry.lastStopGroup = stopGroup
                            vEntry.lastTrackGroup = trackGroup
                            vEntry.lastDoorDirty = doorDirty
                        end
                    end
                end
            end
        end
    end
end

-- ============================================================
-- GUI Thread Helpers
-- ============================================================

local function enqueueCmd(cmd, param)
    Profiler.pendingQueue[#Profiler.pendingQueue + 1] = { cmd = cmd, param = param or {} }
end

local function makeText(str, styleClass)
    local tv = api.gui.comp.TextView.new(str or "")
    tv:setStyleClassList({ styleClass or "railProfiler-text" })
    return tv
end

local function makeBtn(str, onClickFn, styleClass)
    local lbl = makeText(str, styleClass or "railProfiler-btn-text")
    local btn = api.gui.comp.Button.new(lbl, true)
    if onClickFn then
        btn:onClick(onClickFn)
    end
    return btn, lbl
end

local function setStyledText(tv, text, styleClass)
    if not tv then return end
    tv:setText(text or "")
    if styleClass then
        tv:setStyleClassList({ styleClass })
    end
end

local function showGenericClearConfirm(title, msg, isUnsynced, onConfirm)
    Profiler.guiGenericConfirmOnOk = onConfirm
    local cls = isUnsynced and "railProfiler-sync-warn" or "railProfiler-sync-ok"

    if Profiler.guiGenericConfirmWindow and Profiler.guiGenericConfirmMsgView then
        pcall(function() Profiler.guiGenericConfirmWindow:setTitle(title) end)
        Profiler.guiGenericConfirmMsgView:setText(msg)
        Profiler.guiGenericConfirmMsgView:setStyleClassList({ cls })
        Profiler.guiGenericConfirmWindow:setVisible(true, true)
        return
    end

    local dlgLayout = api.gui.layout.BoxLayout.new("VERTICAL")
    local msgView = makeText(msg, cls)
    msgView:setMinimumSize(api.gui.util.Size.new(470, 110))
    Profiler.guiGenericConfirmMsgView = msgView
    dlgLayout:addItem(msgView)

    local btnBar = api.gui.comp.Component.new("railProfiler.genConfirmBar")
    btnBar:setStyleClassList({ "railProfiler-bar" })
    local btnLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    btnBar:setLayout(btnLayout)

    local okBtn = makeBtn(TEXT.btn_confirm_delete, function()
        local cb = Profiler.guiGenericConfirmOnOk
        Profiler.guiGenericConfirmOnOk = nil
        if Profiler.guiGenericConfirmWindow then
            Profiler.guiGenericConfirmWindow:setVisible(false, true)
        end
        if type(cb) == "function" then
            pcall(cb)
        end
    end)

    local cancelBtn = makeBtn(TEXT.btn_cancel, function()
        Profiler.guiGenericConfirmOnOk = nil
        if Profiler.guiGenericConfirmWindow then
            Profiler.guiGenericConfirmWindow:setVisible(false, true)
        end
    end)

    btnLayout:addItem(okBtn)
    btnLayout:addItem(cancelBtn)
    dlgLayout:addItem(btnBar)

    local dlgWrapper = api.gui.comp.Component.new("railProfiler.genConfirmWrapper")
    dlgWrapper:setStyleClassList({ "railProfiler-root" })
    dlgWrapper:setLayout(dlgLayout)

    local dlg = api.gui.comp.Window.new(title, dlgWrapper)
    dlg:addHideOnCloseHandler()
    dlg:setMovable(true)
    dlg:setPinButtonVisible(false)
    dlg:setResizable(false)
    dlg:setSize(api.gui.util.Size.new(530, 240))
    dlg:setPosition(280, 250)
    Profiler.guiGenericConfirmWindow = dlg
end

local function syncRadiusToggleUI(radiusM)
    local target = tonumber(radiusM) or 600
    Profiler.guiRadiusM = target
    for r, entry in pairs(Profiler.guiRadiusToggles or {}) do
        local isSel = (r == target)
        if entry.lbl then
            entry.lbl:setText(isSel and ("● " .. tostring(r) .. "m") or (tostring(r) .. "m"))
            entry.lbl:setStyleClassList({ isSel and "railProfiler-radius-btn-on" or "railProfiler-radius-btn-off" })
        end
    end
    if Profiler.guiRadiusLabel then
        Profiler.guiRadiusLabel:setText(L("tpft_s001") .. tostring(target) .. " m")
    end
end

local function updateBarLabel()
    if not Profiler.guiBarLabel then return end
    Profiler.guiBarLabel:setText(TEXT.bar_btn_idle)
    if not Profiler.guiBarTagLabel then return end
    if Profiler.guiIsRecording then
        Profiler.guiBarTagLabel:setText(TEXT.line_rec_tag)
        Profiler.guiBarTagLabel:setStyleClassList({ "railProfiler-bar-rec" })
        pcall(function() Profiler.guiBarTagLabel:setVisible(true, true) end)
    elseif #(Profiler.guiPendingImports or {}) > 0 then
        local pendingFull = string.format(TEXT.bar_btn_pending_fmt, #Profiler.guiPendingImports)
        local tag = pendingFull:gsub("^" .. TEXT.bar_btn_idle:gsub("([%(%)%.%%%+%-%*%?%[%]%^%$])", "%%%1"), "")
        Profiler.guiBarTagLabel:setText(tag)
        Profiler.guiBarTagLabel:setStyleClassList({ "railProfiler-bar-pending" })
        pcall(function() Profiler.guiBarTagLabel:setVisible(true, true) end)
    else
        Profiler.guiBarTagLabel:setText("")
        Profiler.guiBarTagLabel:setStyleClassList({ "railProfiler-bar-idle" })
        pcall(function() Profiler.guiBarTagLabel:setVisible(false, true) end)
    end
end

local function setStatus(msg, level)
    if Profiler.guiStatusLabel then
        Profiler.guiStatusLabel:setText(msg)
        if level == "err" then
            Profiler.guiStatusLabel:setStyleClassList({ "railProfiler-status-err" })
        elseif level == "rec" then
            Profiler.guiStatusLabel:setStyleClassList({ "railProfiler-status-rec" })
        else
            Profiler.guiStatusLabel:setStyleClassList({ "railProfiler-status" })
        end
    end
end

local function setImportStatus(msg)
    if Profiler.guiImportStatusLabel then
        Profiler.guiImportStatusLabel:setText(msg)
    end
end

local DEFAULT_LINE_COLOR_KEYS = {
    ["096019021"] = true, ["100093013"] = true, ["040087025"] = true, ["027069100"] = true,
    ["079030081"] = true, ["092046015"] = true, ["054031015"] = true, ["000043012"] = true,
    ["016031057"] = true, ["037017053"] = true, ["083039044"] = true, ["084064030"] = true,
    ["071083040"] = true, ["040082065"] = true, ["062054082"] = true, ["049016029"] = true,
    ["034032024"] = true, ["047052021"] = true, ["007056060"] = true, ["040025083"] = true,
}

local function quantizeColorChannel(c)
    if type(c) ~= "number" then return 0 end
    local q = math.floor(c * 5 + 0.5) * 20
    if q < 0 then q = 0 end
    if q > 100 then q = 100 end
    return q
end

local function getLineColorKey(lineId)
    local ok, comp = pcall(function()
        return api.engine.getComponent(lineId, api.type.ComponentType.COLOR)
    end)
    if ok and comp and comp.color then
        local r = comp.color.x or 0
        local g = comp.color.y or 0
        local b = comp.color.z or 0
        local exactKey = string.format("%03.0f%03.0f%03.0f", r * 100, g * 100, b * 100)
        if DEFAULT_LINE_COLOR_KEYS[exactKey] then
            return exactKey
        end
        return string.format("%03d%03d%03d",
            quantizeColorChannel(r), quantizeColorChannel(g), quantizeColorChannel(b))
    end
    return "default"
end

-- ================= Tab 1: Profiler & Station Scanner =================

local function getAllLinesSorted()
    local list = {}
    local ok, lineIds = pcall(function()
        return api.engine.system.lineSystem.getLines()
    end)
    if not ok or not lineIds then return list end

    local railSet = collectRailStationGroupSet()
    for _, lid in pairs(lineIds) do
        local lname = getEntityName(lid)
        local cnt, allRail = inspectLineVehicles(lid)
        local isRail = allRail
        if not isRail then
            isRail = lineStopsTouchRail(lid, railSet)
        end
        list[#list + 1] = {
            id = lid,
            name = lname,
            vehCount = cnt,
            allRailVeh = allRail,
            isRail = isRail,
            colorKey = getLineColorKey(lid),
        }
    end
    table.sort(list, function(a, b)
        return string.lower(a.name) < string.lower(b.name)
    end)
    return list
end

local function refreshLineTable()
    if not Profiler.guiLineTable then return end
    Profiler.guiLineTable:deleteAll()

    local lines = getAllLinesSorted()
    for _, item in ipairs(lines) do
        if (not Profiler.guiFilterRailOnly) or (item.vehCount > 0 and item.allRailVeh) then
            local isLocked = Profiler.guiIsRecording and (Profiler.guiRecordingLines[item.id] == true)
            local isChecked = isLocked or (Profiler.guiSelectedLines[item.id] == true)
            local imgPath = isChecked and "ui/checkbox1.tga" or "ui/checkbox0.tga"
            local checkImg = api.gui.comp.ImageView.new(imgPath)
            local checkBtn = api.gui.comp.Button.new(checkImg, true)

            local capturedId = item.id
            if isLocked then
                pcall(function() checkBtn:setEnabled(false) end)
            else
                checkBtn:onClick(function()
                    if Profiler.guiIsRecording and Profiler.guiRecordingLines[capturedId] then return end
                    if Profiler.guiSelectedLines[capturedId] then
                        Profiler.guiSelectedLines[capturedId] = nil
                        checkImg:setImage("ui/checkbox0.tga", false)
                    else
                        Profiler.guiSelectedLines[capturedId] = true
                        checkImg:setImage("ui/checkbox1.tga", false)
                    end
                end)
            end

            local colorView = api.gui.comp.TextView.new("●")
            colorView:setStyleClassList({ "railProfiler-linecolour" })
            colorView:setName("railProfiler-linecolour-" .. item.colorKey)

            local displayName = isLocked and (item.name .. TEXT.line_rec_tag) or item.name
            local nameView = makeText(displayName, isLocked and "railProfiler-line-locked" or "railProfiler-text")
            local infoStr
            local isRecordable = (item.vehCount == 1 and item.allRailVeh)
            if item.vehCount == 0 then
                infoStr = TEXT.veh_none
            elseif item.allRailVeh then
                infoStr = string.format(TEXT.veh_rail_fmt, item.vehCount)
            else
                infoStr = string.format(TEXT.veh_other_fmt, item.vehCount)
            end
            local infoStyle = isLocked and "railProfiler-line-locked"
                or (isRecordable and "railProfiler-text" or "railProfiler-veh-warn")
            local infoView = makeText(infoStr, infoStyle)

            Profiler.guiLineTable:addRow({ checkBtn, colorView, nameView, infoView })
        end
    end
end

local function validateSelectedLines(onlyNew)
    local validIds = {}
    for lid, selected in pairs(Profiler.guiSelectedLines) do
        if selected and (not onlyNew or not Profiler.guiRecordingLines[lid]) then
            local lname = getEntityName(lid)
            local cnt, allRail = inspectLineVehicles(lid)
            if cnt == 0 then
                return false, string.format(TEXT.err_zero_veh, lname), {}
            elseif cnt > 1 then
                return false, string.format(TEXT.err_multi_veh, lname, cnt), {}
            elseif not allRail then
                return false, string.format(TEXT.err_non_rail, lname), {}
            end
            validIds[#validIds + 1] = lid
        end
    end
    if #validIds == 0 then
        return false, onlyNew and TEXT.err_no_new_line or TEXT.err_no_line, {}
    end
    return true, nil, validIds
end

local function buildProfilerTabPage()
    local layout = api.gui.layout.BoxLayout.new("VERTICAL")

    local guideLabel = makeText(TEXT.guide_text, "railProfiler-guide")
    guideLabel:setMinimumSize(api.gui.util.Size.new(700, 30))
    layout:addItem(guideLabel)

    -- Toolbar
    local topBar = api.gui.comp.Component.new("railProfiler.topBar")
    topBar:setStyleClassList({ "railProfiler-bar" })
    local topLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    topBar:setLayout(topLayout)

    local refreshBtn = makeBtn(TEXT.btn_refresh, function() pcall(refreshLineTable) end)

    local uncheckBtn = makeBtn(TEXT.btn_unselect_all, function()
        Profiler.guiSelectedLines = {}
        pcall(refreshLineTable)
    end)

    local filterBtn, filterLabel = makeBtn(
        Profiler.guiFilterRailOnly and TEXT.btn_filter_rail_on or TEXT.btn_filter_rail,
        function()
            Profiler.guiFilterRailOnly = not Profiler.guiFilterRailOnly
            if Profiler.guiFilterBtnLabel then
                Profiler.guiFilterBtnLabel:setText(
                    Profiler.guiFilterRailOnly and TEXT.btn_filter_rail_on or TEXT.btn_filter_rail)
            end
            pcall(refreshLineTable)
        end)
    Profiler.guiFilterBtnLabel = filterLabel

    topLayout:addItem(refreshBtn)
    topLayout:addItem(uncheckBtn)
    topLayout:addItem(filterBtn)
    layout:addItem(topBar)

    -- Line Selection Table
    local scrollArea = api.gui.comp.ScrollArea.new(api.gui.comp.TextView.new(""), "railProfiler.lineScroll")
    scrollArea:setMinimumSize(api.gui.util.Size.new(700, 155))
    scrollArea:setMaximumSize(api.gui.util.Size.new(700, 155))

    local lineTable = api.gui.comp.Table.new(4, "NONE")
    lineTable:setColWidth(0, 42)
    lineTable:setColWidth(1, 32)
    lineTable:setColWidth(2, 430)
    scrollArea:setContent(lineTable)
    Profiler.guiLineTable = lineTable
    layout:addItem(scrollArea)

    -- Main Actions Row: Record + Refresh Stations/Lines + Scan Station Yards
    local recBar = api.gui.comp.Component.new("railProfiler.recBar")
    recBar:setStyleClassList({ "railProfiler-bar" })
    local recLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    recBar:setLayout(recLayout)

    local recBtn, recBtnLabel = makeBtn(
        Profiler.guiIsRecording and TEXT.btn_stop_rec or TEXT.btn_start_rec,
        function()
            if not Profiler.guiIsRecording then
                local ok, errMsg, validLineIds = validateSelectedLines(false)
                if not ok then
                    setStatus(errMsg, "err")
                    return
                end
                Profiler.guiIsRecording = true
                Profiler.guiRecordingLines = {}
                for _, lid in ipairs(validLineIds) do
                    Profiler.guiRecordingLines[lid] = true
                end
                Profiler.guiSelectedLines = {}
                if Profiler.guiRecBtnLabel then
                    Profiler.guiRecBtnLabel:setText(TEXT.btn_stop_rec)
                    Profiler.guiRecBtnLabel:setStyleClassList({ "railProfiler-rec-btn-active" })
                end
                if Profiler.guiAddRecBtn then
                    pcall(function() Profiler.guiAddRecBtn:setEnabled(true) end)
                end
                updateBarLabel()
                setStatus(TEXT.status_recording, "rec")
                pcall(refreshLineTable)
                enqueueCmd("START", { lineIds = validLineIds })
            else
                Profiler.guiIsRecording = false
                Profiler.guiRecordingLines = {}
                if Profiler.guiRecBtnLabel then
                    Profiler.guiRecBtnLabel:setText(TEXT.btn_start_rec)
                    Profiler.guiRecBtnLabel:setStyleClassList({ "railProfiler-btn-text" })
                end
                if Profiler.guiAddRecBtn then
                    pcall(function() Profiler.guiAddRecBtn:setEnabled(false) end)
                end
                updateBarLabel()
                setStatus(TEXT.status_stopped)
                pcall(refreshLineTable)
                enqueueCmd("STOP", {})
            end
        end,
        Profiler.guiIsRecording and "railProfiler-rec-btn-active" or "railProfiler-btn-text")
    Profiler.guiRecBtnLabel = recBtnLabel

    local addRecBtn = makeBtn(TEXT.btn_add_rec, function()
        if not Profiler.guiIsRecording then return end
        local ok, errMsg, validNewIds = validateSelectedLines(true)
        if not ok then
            setStatus(errMsg, "err")
            return
        end
        for _, lid in ipairs(validNewIds) do
            Profiler.guiRecordingLines[lid] = true
        end
        Profiler.guiSelectedLines = {}
        local totalRec = 0
        for _, v in pairs(Profiler.guiRecordingLines) do
            if v then totalRec = totalRec + 1 end
        end
        pcall(refreshLineTable)
        setStatus(string.format(TEXT.status_added_rec, #validNewIds, totalRec), "rec")
        enqueueCmd("ADD_LINES", { lineIds = validNewIds })
    end)
    pcall(function() addRecBtn:setEnabled(Profiler.guiIsRecording) end)
    Profiler.guiAddRecBtn = addRecBtn

    local exportIdsBtn = makeBtn(TEXT.btn_export_ids, function()
        setStatus(TEXT.status_exported)
        enqueueCmd("EXPORT_IDS", {})
    end)

    local scanBtn = makeBtn(TEXT.btn_scan_stations, function()
        setStatus(string.format(L("tpft_s002"), Profiler.guiRadiusM))
        enqueueCmd("SCAN_STATIONS", { radiusM = Profiler.guiRadiusM })
    end)

    recLayout:addItem(recBtn)
    recLayout:addItem(addRecBtn)
    recLayout:addItem(exportIdsBtn)
    recLayout:addItem(scanBtn)
    layout:addItem(recBar)

    -- Throat Radius Row (Reliable Native Buttons + High-Contrast Active Style)
    local radBar = api.gui.comp.Component.new("railProfiler.radBar")
    radBar:setStyleClassList({ "railProfiler-bar" })
    local radLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    radBar:setLayout(radLayout)

    radLayout:addItem(makeText(L("tpft_s003"), "railProfiler-text"))

    Profiler.guiRadiusToggles = {}
    for _, r in ipairs({ 400, 600, 900 }) do
        local isInit = (Profiler.guiRadiusM == r)
        local capturedR = r
        local btn, lbl = makeBtn(
            isInit and ("● " .. tostring(r) .. "m") or (tostring(r) .. "m"),
            function()
                Profiler.guiRadiusSelectedByUser = true
                syncRadiusToggleUI(capturedR)
                setStatus(string.format(L("tpft_s004"), capturedR))
            end,
            isInit and "railProfiler-radius-btn-on" or "railProfiler-radius-btn-off"
        )
        radLayout:addItem(btn)
        Profiler.guiRadiusToggles[r] = { btn = btn, lbl = lbl }
    end

    local radLbl = makeText(L("tpft_s001") .. tostring(Profiler.guiRadiusM) .. " m", "railProfiler-radius-selected")
    Profiler.guiRadiusLabel = radLbl
    radLayout:addItem(radLbl)
    syncRadiusToggleUI(Profiler.guiRadiusM)
    layout:addItem(radBar)

    -- Compact 4-Cache Status Icons & Quick Clear Panel
    local cacheCard = api.gui.comp.Component.new("railProfiler.cacheStripCard")
    cacheCard:setStyleClassList({ "railProfiler-cache-card" })
    local cacheLay = api.gui.layout.BoxLayout.new("VERTICAL")
    cacheCard:setLayout(cacheLay)

    cacheLay:addItem(makeText(
        L("tpft_s005"),
        "railProfiler-cache-title"))

    local function makeCacheRow(rowId, initText, btnText, onBtnClick)
        local row = api.gui.comp.Component.new(rowId)
        row:setStyleClassList({ "railProfiler-cache-row" })
        local rLay = api.gui.layout.BoxLayout.new("HORIZONTAL")
        row:setLayout(rLay)

        local lbl = makeText(initText, "railProfiler-sync-empty")
        lbl:setMinimumSize(api.gui.util.Size.new(555, 25))
        lbl:setMaximumSize(api.gui.util.Size.new(555, 25))
        local btn = makeBtn(btnText, onBtnClick)
        rLay:addItem(lbl)
        rLay:addItem(btn)
        cacheLay:addItem(row)
        return lbl
    end

    -- 1. Trajectory cache row
    Profiler.guiCacheSessLabel = makeCacheRow(
        "railProfiler.cacheRow1",
        L("tpft_s006"),
        L("tpft_s007"),
        function()
            local sum = Profiler.guiCacheSummary
            local total = sum and #(sum.sessions or {}) or 0
            if total == 0 then
                setStatus(L("tpft_s008"))
                return
            end
            local unsynced = (sum and sum.unsyncedSessionCount or 0) > 0
            local msg = unsynced
                and string.format(L("tpft_s009"),
                    total, sum.unsyncedSessionCount)
                or string.format(L("tpft_s010"), total)
            showGenericClearConfirm(TEXT.confirm_clear_title, msg, unsynced, function()
                Profiler.guiIsRecording = false
                Profiler.guiRecordingLines = {}
                if Profiler.guiRecBtnLabel then
                    Profiler.guiRecBtnLabel:setText(TEXT.btn_start_rec)
                    Profiler.guiRecBtnLabel:setStyleClassList({ "railProfiler-btn-text" })
                end
                if Profiler.guiAddRecBtn then
                    pcall(function() Profiler.guiAddRecBtn:setEnabled(false) end)
                end
                updateBarLabel()
                pcall(refreshLineTable)
                setStatus(TEXT.status_cleared)
                enqueueCmd("CLEAR", {})
            end)
        end)

    -- 2. Stations & lines cache row
    Profiler.guiCacheStLnLabel = makeCacheRow(
        "railProfiler.cacheRow2",
        L("tpft_s011"),
        L("tpft_s012"),
        function()
            local sum = Profiler.guiCacheSummary
            local hasData = sum and ((sum.stationCount or 0) > 0 or (sum.lineCount or 0) > 0)
            if not hasData then
                setStatus(L("tpft_s013"))
                return
            end
            local unsynced = not sum.stLnAllSynced
            local msg = unsynced
                and L("tpft_s014")
                or L("tpft_s015")
            showGenericClearConfirm(L("tpft_s016"), msg, unsynced, function()
                setStatus(L("tpft_s017"))
                enqueueCmd("CLEAR_STATIONS_LINES", {})
            end)
        end)

    -- 3. Station yard & throat cache row
    Profiler.guiCacheYardLabel = makeCacheRow(
        "railProfiler.cacheRow3",
        L("tpft_s018"),
        L("tpft_s019"),
        function()
            local sum = Profiler.guiCacheSummary
            local hasYard = sum and (sum.yardStationCount or 0) > 0
            if not hasYard then
                setStatus(L("tpft_s020"))
                return
            end
            local unsynced = not sum.yardSynced
            local msg = unsynced
                and L("tpft_s021")
                or L("tpft_s022")
            showGenericClearConfirm(L("tpft_s023"), msg, unsynced, function()
                setStatus(TEXT.status_scan_cleared)
                enqueueCmd("CLEAR_STATIONS", {})
            end)
        end)

    -- 4. Pending line imports cache row
    Profiler.guiCachePendingLabel = makeCacheRow(
        "railProfiler.cacheRow4",
        L("tpft_s024"),
        L("tpft_s025"),
        function()
            local switched = false
            if Profiler.guiTabWidget then
                switched = pcall(function() Profiler.guiTabWidget:setCurrentTab(2, true) end)
            end
            if not switched then
                setStatus(L("tpft_s026"))
            end
        end)

    layout:addItem(cacheCard)

    -- Bottom Status Label
    local statusLabel = makeText(TEXT.status_ready, "railProfiler-status")
    statusLabel:setMinimumSize(api.gui.util.Size.new(700, 30))
    Profiler.guiStatusLabel = statusLabel
    layout:addItem(statusLabel)

    local page = api.gui.comp.Component.new("railProfiler.tab1Page")
    page:setStyleClassList({ "railProfiler-root" })
    page:setLayout(layout)
    return page
end

-- ================= Tab 2: Power Standardization (Read-Only) =================

local function refreshPowerTab()
    if not Profiler.guiPowerSourceLabel then return end

    if not okStdCfg or type(stdConfigMod) ~= "table" or type(stdConfigMod.loadEffectiveConfig) ~= "function" then
        Profiler.guiPowerSourceLabel:setText(TEXT.power_unavailable)
        if Profiler.guiPowerTogglesLabel then Profiler.guiPowerTogglesLabel:setText("") end
        if Profiler.guiEmuTable then Profiler.guiEmuTable:deleteAll() end
        if Profiler.guiLocoTable then Profiler.guiLocoTable:deleteAll() end
        return
    end

    local cfg, isCustom = stdConfigMod.loadEffectiveConfig()
    if isCustom then
        Profiler.guiPowerSourceLabel:setText(
            string.format(L("tpft_s027"), tostring(cfg.signature or "custom")))
    else
        Profiler.guiPowerSourceLabel:setText(L("tpft_s028"))
    end

    local function yn(v) return v and L("tpft_s029") or L("tpft_s030") end
    if Profiler.guiPowerTogglesLabel then
        Profiler.guiPowerTogglesLabel:setText(string.format(
            L("tpft_s031"),
            yn(cfg.standardizeEMUs),
            yn(cfg.standardizeCoaches), tonumber(cfg.coachWeightT or 48), tonumber(cfg.coachMaxSpeedKmh or 210),
            yn(cfg.standardizeLocomotives),
            yn(cfg.halveDoubleUnitLocos ~= false)
        ))
    end

    if Profiler.guiEmuTable then
        Profiler.guiEmuTable:deleteAll()
        Profiler.guiEmuTable:addRow({
            makeText(L("tpft_s032")),
            makeText(L("tpft_s033")),
            makeText(L("tpft_s034")),
            makeText(L("tpft_s035")),
            makeText(L("tpft_s036")),
        })
        for _, r in ipairs(cfg.emuRanges or {}) do
            local w = tonumber(r.weightT or 55)
            local kwT = tonumber(r.kwPerTon or 0)
            local knT = tonumber(r.knPerTon or 0)
            Profiler.guiEmuTable:addRow({
                makeText(string.format("%d – %d", tonumber(r.minKmh or 0), tonumber(r.maxKmh or 0))),
                makeText(string.format("%.1f", w)),
                makeText(string.format("%.2f", kwT)),
                makeText(string.format("%.2f", knT)),
                makeText(string.format("%.0f kW / %.1f kN", kwT * w, knT * w)),
            })
        end
    end

    if Profiler.guiLocoTable then
        Profiler.guiLocoTable:deleteAll()
        Profiler.guiLocoTable:addRow({
            makeText(L("tpft_s032")),
            makeText(L("tpft_s037")),
            makeText(L("tpft_s038")),
            makeText(L("tpft_s039")),
        })
        for _, r in ipairs(cfg.locoRanges or {}) do
            Profiler.guiLocoTable:addRow({
                makeText(string.format("%d – %d", tonumber(r.minKmh or 0), tonumber(r.maxKmh or 0))),
                makeText(string.format("%.1f", tonumber(r.weightT or 126))),
                makeText(string.format("%.0f", tonumber(r.powerKw or 0))),
                makeText(string.format("%.0f", tonumber(r.tractiveEffortKn or 0))),
            })
        end
    end
end

local function buildPowerTabPage()
    local layout = api.gui.layout.BoxLayout.new("VERTICAL")

    local hintLbl = makeText(TEXT.power_hint, "railProfiler-guide")
    hintLbl:setMinimumSize(api.gui.util.Size.new(690, 56))
    layout:addItem(hintLbl)

    local srcLbl = makeText("", "railProfiler-status")
    Profiler.guiPowerSourceLabel = srcLbl
    layout:addItem(srcLbl)

    local togLbl = makeText("", "railProfiler-guide")
    Profiler.guiPowerTogglesLabel = togLbl
    layout:addItem(togLbl)

    local emuTitle = makeText(L("tpft_s040"), "railProfiler-section")
    layout:addItem(emuTitle)

    local emuScroll = api.gui.comp.ScrollArea.new(api.gui.comp.TextView.new(""), "railProfiler.emuScroll")
    emuScroll:setMinimumSize(api.gui.util.Size.new(690, 200))
    emuScroll:setMaximumSize(api.gui.util.Size.new(690, 200))
    local emuTable = api.gui.comp.Table.new(5, "NONE")
    emuTable:setColWidth(0, 130)
    emuTable:setColWidth(1, 110)
    emuTable:setColWidth(2, 125)
    emuTable:setColWidth(3, 125)
    emuScroll:setContent(emuTable)
    Profiler.guiEmuTable = emuTable
    layout:addItem(emuScroll)

    local locoTitle = makeText(L("tpft_s041"), "railProfiler-section")
    layout:addItem(locoTitle)

    local locoScroll = api.gui.comp.ScrollArea.new(api.gui.comp.TextView.new(""), "railProfiler.locoScroll")
    locoScroll:setMinimumSize(api.gui.util.Size.new(690, 150))
    locoScroll:setMaximumSize(api.gui.util.Size.new(690, 150))
    local locoTable = api.gui.comp.Table.new(4, "NONE")
    locoTable:setColWidth(0, 150)
    locoTable:setColWidth(1, 140)
    locoTable:setColWidth(2, 150)
    locoScroll:setContent(locoTable)
    Profiler.guiLocoTable = locoTable
    layout:addItem(locoScroll)

    local page = api.gui.comp.Component.new("railProfiler.tab2Page")
    page:setStyleClassList({ "railProfiler-root" })
    page:setLayout(layout)
    return page
end

-- ================= Tab 3: In-Game Line Importer =================

local function actionBadgeText(action)
    if action == "create" then return L("tpft_s042") end
    if action == "overwrite" then return L("tpft_s043") end
    if action == "platform" then return L("tpft_s044") end
    return L("tpft_s045")
end

local function precheckImportItem(item)
    local issues = {}
    if type(item.stops) ~= "table" or #item.stops < 2 then
        issues[#issues + 1] = L("tpft_s046")
    end
    if item.action ~= "create" then
        local lid = tonumber(item.lineId) or -1
        if lid <= 0 or not api.engine.entityExists(lid) then
            issues[#issues + 1] = string.format(L("tpft_s047"), lid)
        end
    end
    for idx, st in ipairs(item.stops or {}) do
        local sgId = tonumber(st.stationGroup) or -1
        if sgId <= 0 or not api.engine.entityExists(sgId) then
            issues[#issues + 1] = string.format(L("tpft_s048"),
                idx, tostring(st.name or sgId), sgId)
        else
            local terms = getRailTerminalsForStationGroup(sgId)
            if #terms == 0 then
                issues[#issues + 1] = string.format(L("tpft_s049"), idx, tostring(st.name or sgId))
            else
                local plat = tonumber(st.platform) or 0
                if plat > #terms then
                    issues[#issues + 1] = string.format(L("tpft_s050"),
                        idx, tostring(st.name or sgId), plat, #terms)
                end
            end
        end
    end
    return issues
end

local function showImportItemDetails(item)
    if not Profiler.guiImportDetailLabel then return end
    if not item then
        Profiler.guiImportDetailLabel:setText(L("tpft_s051"))
        return
    end

    local lines = {}
    local actionName = (item.action == "create" and L("tpft_s052"))
        or (item.action == "overwrite" and L("tpft_s053"))
        or L("tpft_s054")
    lines[#lines + 1] = string.format(L("tpft_s055"),
        tostring(item.name or ""),
        actionName,
        (tonumber(item.lineId) and tonumber(item.lineId) > 0) and string.format(L("tpft_s056"), tostring(item.lineId)) or "")

    if type(item.reason) == "string" and #item.reason > 0 then
        lines[#lines + 1] = L("tpft_s057") .. item.reason
    end

    if item.action == "overwrite" and type(item.oldStopNames) == "table" and #item.oldStopNames > 0 then
        lines[#lines + 1] = L("tpft_s058") .. table.concat(item.oldStopNames, " → ")
    end

    lines[#lines + 1] = ""
    lines[#lines + 1] = string.format(L("tpft_s059"), #(item.stops or {}))
    for idx, st in ipairs(item.stops or {}) do
        local sgId = tonumber(st.stationGroup) or -1
        local liveName = (sgId > 0 and api.engine.entityExists(sgId)) and getEntityName(sgId) or tostring(st.name or sgId)
        local plat = tonumber(st.platform) or 0
        local platDesc = (plat >= 1) and string.format(L("tpft_s060"), plat) or L("tpft_s061")
        local totalRail = (sgId > 0 and api.engine.entityExists(sgId)) and #getRailTerminalsForStationGroup(sgId) or 0
        lines[#lines + 1] = string.format(L("tpft_s062"),
            idx, liveName, sgId, totalRail, platDesc)
    end

    local issues = precheckImportItem(item)
    if #issues > 0 then
        lines[#lines + 1] = ""
        lines[#lines + 1] = L("tpft_s063")
        for _, iss in ipairs(issues) do
            lines[#lines + 1] = "  ✗ " .. iss
        end
    else
        lines[#lines + 1] = ""
        lines[#lines + 1] = L("tpft_s064")
    end

    Profiler.guiImportDetailLabel:setText(table.concat(lines, "\n"))
end

local function refreshImportTab()
    if not Profiler.guiImportTable then return end
    Profiler.guiImportTable:deleteAll()

    local items = Profiler.guiPendingImports or {}
    local nCreate, nOverwrite, nPlatform = 0, 0, 0
    for _, it in ipairs(items) do
        if it.action == "create" then nCreate = nCreate + 1
        elseif it.action == "overwrite" then nOverwrite = nOverwrite + 1
        else nPlatform = nPlatform + 1 end
    end

    if Profiler.guiImportSummaryLabel then
        if #items == 0 then
            Profiler.guiImportSummaryLabel:setText(TEXT.import_empty)
        else
            Profiler.guiImportSummaryLabel:setText(string.format(
                L("tpft_s065"),
                #items, nCreate, nOverwrite, nPlatform))
        end
    end

    local selectedItem = nil
    for _, item in ipairs(items) do
        local key = tostring(item.key or item.name or "")
        if Profiler.guiPendingChecked[key] == nil then
            Profiler.guiPendingChecked[key] = true
        end
        if Profiler.guiSelectedImportKey == key then
            selectedItem = item
        end

        local isChecked = Profiler.guiPendingChecked[key] == true
        local chkImg = api.gui.comp.ImageView.new(isChecked and "ui/checkbox1.tga" or "ui/checkbox0.tga")
        local chkBtn = api.gui.comp.Button.new(chkImg, true)
        chkBtn:onClick(function()
            if Profiler.guiImportBusy then return end
            Profiler.guiPendingChecked[key] = not (Profiler.guiPendingChecked[key] == true)
            chkImg:setImage(Profiler.guiPendingChecked[key] and "ui/checkbox1.tga" or "ui/checkbox0.tga", false)
        end)

        local badgeView = makeText(actionBadgeText(item.action), "railProfiler-text")
        local titleView = makeText(
            string.format(L("tpft_s066"), tostring(item.name or ""), #(item.stops or {})), "railProfiler-text")

        local capturedItem = item
        local viewBtn = makeBtn(TEXT.btn_view_route, function()
            Profiler.guiSelectedImportKey = key
            pcall(showImportItemDetails, capturedItem)
        end)

        Profiler.guiImportTable:addRow({ chkBtn, badgeView, titleView, viewBtn })
    end

    if not selectedItem and #items > 0 then
        selectedItem = items[1]
        Profiler.guiSelectedImportKey = tostring(selectedItem.key or selectedItem.name or "")
    end
    showImportItemDetails(selectedItem)
    updateBarLabel()
end

local function buildApiLineStops(item, oldLineComp)
    local apiStops = {}
    for idx, st in ipairs(item.stops or {}) do
        local sgId = tonumber(st.stationGroup) or -1
        if sgId <= 0 or not api.engine.entityExists(sgId) then
            return nil, string.format(L("tpft_s067"), idx, tostring(st.name or sgId), sgId)
        end
        local terms = getRailTerminalsForStationGroup(sgId)
        if #terms == 0 then
            return nil, string.format(L("tpft_s068"), idx, tostring(st.name or sgId))
        end

        local stop = api.type.Line.Stop.new()
        stop.stationGroup = sgId

        local plat = tonumber(st.platform) or 0
        local oldStop = (oldLineComp and oldLineComp.stops and oldLineComp.stops[idx]) or nil
        local sameOldSg = (oldStop ~= nil and oldStop.stationGroup == sgId)

        if sameOldSg then
            stop.loadMode = oldStop.loadMode
            stop.minWaitingTime = oldStop.minWaitingTime
            stop.maxWaitingTime = oldStop.maxWaitingTime
            stop.waypoints = oldStop.waypoints
            stop.stopConfig = oldStop.stopConfig
        end

        if plat >= 1 then
            if plat > #terms then
                return nil, string.format(L("tpft_s069"),
                    idx, tostring(st.name or sgId), plat, #terms)
            end
            stop.station = terms[plat].stationIdx0
            stop.terminal = terms[plat].terminalIdx0
        elseif sameOldSg then
            stop.station = oldStop.station
            stop.terminal = oldStop.terminal
        else
            stop.station = terms[1].stationIdx0
            stop.terminal = terms[1].terminalIdx0
        end

        apiStops[idx] = stop
    end
    return apiStops, nil
end

local function executeCheckedLineImports()
    if Profiler.guiImportBusy then return end

    local queue = {}
    for _, item in ipairs(Profiler.guiPendingImports or {}) do
        local key = tostring(item.key or item.name or "")
        if Profiler.guiPendingChecked[key] == true then
            queue[#queue + 1] = item
        end
    end

    if #queue == 0 then
        setImportStatus(L("tpft_s070"))
        return
    end

    Profiler.guiImportBusy = true
    setImportStatus(string.format(L("tpft_s071"), #queue))

    local playerEnt = nil
    pcall(function()
        if api.engine.util and api.engine.util.getPlayer then
            playerEnt = api.engine.util.getPlayer()
        end
    end)
    if not playerEnt then
        pcall(function()
            if game and game.interface and game.interface.getPlayer then
                playerEnt = game.interface.getPlayer()
            end
        end)
    end

    local existingLineCount = 0
    pcall(function()
        existingLineCount = #(api.engine.system.lineSystem.getLines() or {})
    end)

    local succeededKeys = {}
    local failedMsgs = {}
    local colorOffset = existingLineCount

    local function runAt(i)
        if i > #queue then
            Profiler.guiImportBusy = false
            if #succeededKeys > 0 then
                -- Remove succeeded items locally and notify Engine thread to persist & refresh IDs
                local doneSet = {}
                for _, k in ipairs(succeededKeys) do doneSet[k] = true end
                local remain = {}
                for _, it in ipairs(Profiler.guiPendingImports or {}) do
                    if not doneSet[tostring(it.key or it.name or "")] then
                        remain[#remain + 1] = it
                    end
                end
                Profiler.guiPendingImports = remain
                Profiler.guiLoadedImportRev = (tonumber(Profiler.guiLoadedImportRev) or 0) + 1
                enqueueCmd("MARK_LINES_IMPORTED", { keys = succeededKeys })
            end

            local msg = string.format(L("tpft_s072"), #succeededKeys, #failedMsgs)
            if #succeededKeys > 0 then
                msg = msg .. L("tpft_s073")
            end
            if #failedMsgs > 0 then
                msg = msg .. L("tpft_s074") .. table.concat(failedMsgs, L("tpft_s075"))
            end
            setImportStatus(msg)
            pcall(refreshImportTab)
            pcall(refreshLineTable)
            return
        end

        local item = queue[i]
        local key = tostring(item.key or item.name or "")
        local lname = tostring(item.name or key)

        local okExec, errExec = pcall(function()
            if item.action == "create" then
                local apiStops, sErr = buildApiLineStops(item, nil)
                if not apiStops then
                    failedMsgs[#failedMsgs + 1] = lname .. "(" .. tostring(sErr) .. ")"
                    runAt(i + 1)
                    return
                end

                local line = api.type.Line.new()
                for sIdx, stop in ipairs(apiStops) do
                    line.stops[sIdx] = stop
                end
                pcall(function()
                    local tm = line.vehicleInfo.transportModes
                    if api.type.enum and api.type.enum.TransportMode and api.type.enum.TransportMode.TRAIN ~= nil then
                        tm[api.type.enum.TransportMode.TRAIN + 1] = 1
                        if api.type.enum.TransportMode.ELECTRIC_TRAIN ~= nil then
                            tm[api.type.enum.TransportMode.ELECTRIC_TRAIN + 1] = 1
                        end
                    end
                    line.vehicleInfo.transportModes = tm
                end)

                colorOffset = colorOffset + 1
                local c = DEFAULT_LINE_COLORS[((colorOffset - 1) % #DEFAULT_LINE_COLORS) + 1]
                local colorVec = api.type.Vec3f.new(c[1], c[2], c[3])
                local cmd = api.cmd.make.createLine(lname, colorVec, playerEnt, line)
                api.cmd.sendCommand(cmd, function(res, success)
                    if success then
                        succeededKeys[#succeededKeys + 1] = key
                        print("[RailProfiler] Created line: " .. lname .. " -> entity=" .. tostring(res and res.resultEntity or "ok"))
                    else
                        failedMsgs[#failedMsgs + 1] = lname .. L("tpft_s076")
                        print("[RailProfiler] Failed to create line: " .. lname)
                    end
                    runAt(i + 1)
                end)
            else
                local lid = tonumber(item.lineId) or -1
                if lid <= 0 or not api.engine.entityExists(lid) then
                    failedMsgs[#failedMsgs + 1] = lname .. L("tpft_s077")
                    runAt(i + 1)
                    return
                end
                local oldLine = api.engine.getComponent(lid, api.type.ComponentType.LINE)
                local apiStops, sErr = buildApiLineStops(item, oldLine)
                if not apiStops then
                    failedMsgs[#failedMsgs + 1] = lname .. "(" .. tostring(sErr) .. ")"
                    runAt(i + 1)
                    return
                end

                local line = api.type.Line.new()
                if oldLine and oldLine.vehicleInfo then
                    line.vehicleInfo = oldLine.vehicleInfo
                end
                for sIdx, stop in ipairs(apiStops) do
                    line.stops[sIdx] = stop
                end

                local cmd = api.cmd.make.updateLine(lid, line)
                api.cmd.sendCommand(cmd, function(_, success)
                    if success then
                        succeededKeys[#succeededKeys + 1] = key
                        print("[RailProfiler] Updated line: " .. lname .. " (id=" .. tostring(lid) .. ")")
                    else
                        failedMsgs[#failedMsgs + 1] = lname .. L("tpft_s078")
                        print("[RailProfiler] Failed to update line: " .. lname)
                    end
                    runAt(i + 1)
                end)
            end
        end)

        if not okExec then
            failedMsgs[#failedMsgs + 1] = lname .. "(" .. tostring(errExec) .. ")"
            print("[RailProfiler] Exception importing line " .. lname .. ": " .. tostring(errExec))
            runAt(i + 1)
        end
    end

    runAt(1)
end

local function showImportConfirmDialog()
    local cCreate, cOverwrite, cPlat = 0, 0, 0
    for _, item in ipairs(Profiler.guiPendingImports or {}) do
        local key = tostring(item.key or item.name or "")
        if Profiler.guiPendingChecked[key] == true then
            if item.action == "create" then cCreate = cCreate + 1
            elseif item.action == "overwrite" then cOverwrite = cOverwrite + 1
            else cPlat = cPlat + 1 end
        end
    end
    local total = cCreate + cOverwrite + cPlat
    if total == 0 then
        setImportStatus(L("tpft_s079"))
        return
    end

    local msg = string.format(
        L("tpft_s080"),
        total, cCreate, cOverwrite, cPlat)

    if Profiler.guiImportConfirmWindow and Profiler.guiImportConfirmMsgView then
        Profiler.guiImportConfirmMsgView:setText(msg)
        Profiler.guiImportConfirmWindow:setVisible(true, true)
        return
    end

    local dlgLayout = api.gui.layout.BoxLayout.new("VERTICAL")
    local msgView = makeText(msg, "railProfiler-guide")
    msgView:setMinimumSize(api.gui.util.Size.new(470, 140))
    Profiler.guiImportConfirmMsgView = msgView
    dlgLayout:addItem(msgView)

    local btnBar = api.gui.comp.Component.new("railProfiler.impConfirmBar")
    btnBar:setStyleClassList({ "railProfiler-bar" })
    local btnLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    btnBar:setLayout(btnLayout)

    local yesBtn = makeBtn(TEXT.btn_confirm_import, function()
        if Profiler.guiImportConfirmWindow then
            Profiler.guiImportConfirmWindow:setVisible(false, true)
        end
        executeCheckedLineImports()
    end)

    local cancelBtn = makeBtn(TEXT.btn_cancel, function()
        if Profiler.guiImportConfirmWindow then
            Profiler.guiImportConfirmWindow:setVisible(false, true)
        end
    end)

    btnLayout:addItem(yesBtn)
    btnLayout:addItem(cancelBtn)
    dlgLayout:addItem(btnBar)

    local wrapper = api.gui.comp.Component.new("railProfiler.impConfirmWrapper")
    wrapper:setStyleClassList({ "railProfiler-root" })
    wrapper:setLayout(dlgLayout)

    local dlg = api.gui.comp.Window.new(TEXT.confirm_import_title, wrapper)
    dlg:addHideOnCloseHandler()
    dlg:setMovable(true)
    dlg:setPinButtonVisible(false)
    dlg:setResizable(false)
    dlg:setSize(api.gui.util.Size.new(530, 270))
    dlg:setPosition(280, 240)
    Profiler.guiImportConfirmWindow = dlg
end

local function showDiscardConfirmDialog()
    if #(Profiler.guiPendingImports or {}) == 0 then
        setImportStatus(L("tpft_s081"))
        return
    end
    showGenericClearConfirm(TEXT.confirm_discard_title, TEXT.confirm_discard_msg, true, function()
        Profiler.guiPendingImports = {}
        Profiler.guiPendingChecked = {}
        Profiler.guiSelectedImportKey = nil
        Profiler.guiLoadedImportRev = (tonumber(Profiler.guiLoadedImportRev) or 0) + 1
        enqueueCmd("CLEAR_PENDING_IMPORTS", {})
        setImportStatus(L("tpft_s082"))
        pcall(refreshImportTab)
    end)
end

local function buildImportTabPage()
    local layout = api.gui.layout.BoxLayout.new("VERTICAL")

    local guideLbl = makeText(TEXT.import_guide, "railProfiler-guide")
    guideLbl:setMinimumSize(api.gui.util.Size.new(690, 56))
    layout:addItem(guideLbl)

    local sumLbl = makeText(TEXT.import_empty, "railProfiler-status")
    Profiler.guiImportSummaryLabel = sumLbl
    layout:addItem(sumLbl)

    -- Toolbar
    local bar = api.gui.comp.Component.new("railProfiler.importBar")
    bar:setStyleClassList({ "railProfiler-bar" })
    local barLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    bar:setLayout(barLayout)

    local allBtn = makeBtn(TEXT.btn_select_all, function()
        if Profiler.guiImportBusy then return end
        for _, it in ipairs(Profiler.guiPendingImports or {}) do
            Profiler.guiPendingChecked[tostring(it.key or it.name or "")] = true
        end
        pcall(refreshImportTab)
    end)

    local noneBtn = makeBtn(TEXT.btn_select_none, function()
        if Profiler.guiImportBusy then return end
        for _, it in ipairs(Profiler.guiPendingImports or {}) do
            Profiler.guiPendingChecked[tostring(it.key or it.name or "")] = false
        end
        pcall(refreshImportTab)
    end)

    local refBtn = makeBtn(TEXT.btn_refresh_import, function() pcall(refreshImportTab) end)

    barLayout:addItem(allBtn)
    barLayout:addItem(noneBtn)
    barLayout:addItem(refBtn)
    layout:addItem(bar)

    -- Pending Line Changes Table
    local tblScroll = api.gui.comp.ScrollArea.new(api.gui.comp.TextView.new(""), "railProfiler.importListScroll")
    tblScroll:setMinimumSize(api.gui.util.Size.new(690, 140))
    tblScroll:setMaximumSize(api.gui.util.Size.new(690, 140))
    local impTable = api.gui.comp.Table.new(4, "NONE")
    impTable:setColWidth(0, 42)
    impTable:setColWidth(1, 80)
    impTable:setColWidth(2, 410)
    tblScroll:setContent(impTable)
    Profiler.guiImportTable = impTable
    layout:addItem(tblScroll)

    -- Route Detail Panel
    local detailTitle = makeText(L("tpft_s083"), "railProfiler-section")
    layout:addItem(detailTitle)

    local detailLbl = makeText("", "railProfiler-detail")
    Profiler.guiImportDetailLabel = detailLbl

    local detailScroll = api.gui.comp.ScrollArea.new(detailLbl, "railProfiler.importDetailScroll")
    detailScroll:setMinimumSize(api.gui.util.Size.new(690, 135))
    detailScroll:setMaximumSize(api.gui.util.Size.new(690, 135))
    layout:addItem(detailScroll)

    -- Action Row + Status
    local actBar = api.gui.comp.Component.new("railProfiler.importActBar")
    actBar:setStyleClassList({ "railProfiler-bar" })
    local actLayout = api.gui.layout.BoxLayout.new("HORIZONTAL")
    actBar:setLayout(actLayout)

    local runBtn = makeBtn(TEXT.btn_import_selected, function() pcall(showImportConfirmDialog) end, "railProfiler-rec-btn-active")
    local discardBtn = makeBtn(TEXT.btn_clear_pending, function() pcall(showDiscardConfirmDialog) end)

    actLayout:addItem(runBtn)
    actLayout:addItem(discardBtn)
    layout:addItem(actBar)

    local stLbl = makeText(L("tpft_s084"), "railProfiler-status")
    stLbl:setMinimumSize(api.gui.util.Size.new(690, 32))
    Profiler.guiImportStatusLabel = stLbl
    layout:addItem(stLbl)

    local page = api.gui.comp.Component.new("railProfiler.tab3Page")
    page:setStyleClassList({ "railProfiler-root" })
    page:setLayout(layout)
    return page
end

-- ================= Compact 4-Cache Status Updater (Embedded in Tab 1) =================

local function buildCacheSummaryFromState(st)
    local sum = {
        sessions = {},
        totalVehCount = 0,
        unsyncedSessionCount = 0,
        lastSessionsClearedAt = tostring(st.lastSessionsClearedAt or ""),
        stationCount = 0,
        lineCount = 0,
        stationsLinesGen = tonumber(st.stationsLinesGen) or 0,
        stationsSyncedGen = tonumber(st.stationsSyncedGen) or 0,
        stationsSyncedAt = tostring(st.stationsSyncedAt or ""),
        linesSyncedGen = tonumber(st.linesSyncedGen) or 0,
        linesSyncedAt = tostring(st.linesSyncedAt or ""),
        stSynced = false,
        lnSynced = false,
        stLnAllSynced = false,
        yardStationCount = 0,
        yardEdgeCount = 0,
        yardRadiusM = 600,
        yardGen = tonumber(st.stationStructuresGen) or 0,
        yardSyncedGen = tonumber(st.stationStructuresSyncedGen) or 0,
        yardSyncedAt = tostring(st.stationStructuresSyncedAt or ""),
        yardSynced = false,
        lastYardClearedAt = tostring(st.lastYardClearedAt or ""),
        pendingCount = #(st.pendingLineImports or {}),
        pendingClearedByImport = (st.pendingImportClearedByImport == true),
        pendingLastImportedCount = tonumber(st.pendingImportLastImportedCount) or 0,
    }

    -- 1. Trajectory sessions
    for idx, sess in ipairs(st.sessions or {}) do
        if type(sess) == "table" then
            local vehCnt = 0
            if type(sess.vehicles) == "table" then
                for _ in pairs(sess.vehicles) do
                    vehCnt = vehCnt + 1
                end
            end
            sum.totalVehCount = sum.totalVehCount + vehCnt
            local isSynced = (sess.synced == true)
            if not isSynced then
                sum.unsyncedSessionCount = sum.unsyncedSessionCount + 1
            end
            sum.sessions[#sum.sessions + 1] = {
                index = idx,
                vehCount = vehCnt,
                synced = isSynced,
            }
        end
    end

    -- 2. Stations & lines cache
    for _ in pairs(st.stations or {}) do sum.stationCount = sum.stationCount + 1 end
    for _ in pairs(st.lines or {}) do sum.lineCount = sum.lineCount + 1 end
    local hasStLn = (sum.stationCount > 0) or (sum.lineCount > 0)
    if hasStLn then
        sum.stSynced = (sum.stationCount == 0) or (sum.stationsLinesGen > 0 and sum.stationsSyncedGen == sum.stationsLinesGen)
        sum.lnSynced = (sum.lineCount == 0) or (sum.stationsLinesGen > 0 and sum.linesSyncedGen == sum.stationsLinesGen)
        sum.stLnAllSynced = sum.stSynced and sum.lnSynced
    end

    -- 3. Station yard & throat structures cache
    local ss = st.stationStructures
    if type(ss) == "table" then
        sum.yardRadiusM = tonumber(ss.throatRadiusM) or 600
        if type(ss.stations) == "table" then
            for _, yst in pairs(ss.stations) do
                sum.yardStationCount = sum.yardStationCount + 1
                if type(yst) == "table" then
                    sum.yardEdgeCount = sum.yardEdgeCount + (tonumber(yst.edgeCount) or 0)
                end
            end
        end
    end
    if sum.yardStationCount > 0 then
        sum.yardSynced = (sum.yardGen > 0 and sum.yardSyncedGen == sum.yardGen)
    end

    return sum
end

local function refreshCacheStrip()
    local sum = Profiler.guiCacheSummary or buildCacheSummaryFromState(Profiler.savedData)

    -- 1. Trajectory sessions cache
    if Profiler.guiCacheSessLabel then
        local totalSess = #sum.sessions
        if totalSess == 0 then
            if sum.lastSessionsClearedAt ~= "" then
                setStyledText(Profiler.guiCacheSessLabel,
                    string.format(L("tpft_s085"), sum.lastSessionsClearedAt),
                    "railProfiler-sync-ok")
            else
                setStyledText(Profiler.guiCacheSessLabel,
                    L("tpft_s006"),
                    "railProfiler-sync-empty")
            end
        elseif sum.unsyncedSessionCount == 0 then
            setStyledText(Profiler.guiCacheSessLabel,
                string.format(L("tpft_s086"), totalSess, sum.totalVehCount),
                "railProfiler-sync-ok")
        else
            setStyledText(Profiler.guiCacheSessLabel,
                string.format(L("tpft_s087"),
                    totalSess, sum.totalVehCount, sum.unsyncedSessionCount),
                "railProfiler-sync-warn")
        end
    end

    -- 2. Stations & lines cache
    if Profiler.guiCacheStLnLabel then
        if sum.stationCount == 0 and sum.lineCount == 0 then
            setStyledText(Profiler.guiCacheStLnLabel,
                L("tpft_s088"),
                "railProfiler-sync-empty")
        elseif sum.stLnAllSynced then
            setStyledText(Profiler.guiCacheStLnLabel,
                string.format(L("tpft_s089"),
                    sum.stationCount, sum.lineCount),
                "railProfiler-sync-ok")
        else
            local sub = L("tpft_s090")
            if sum.stSynced and not sum.lnSynced then
                sub = L("tpft_s091")
            elseif (not sum.stSynced) and sum.lnSynced then
                sub = "线路已同步，站点待同步"
            end
            setStyledText(Profiler.guiCacheStLnLabel,
                string.format("● [站线] %d站 / %d线 · %s",
                    sum.stationCount, sum.lineCount, sub),
                "railProfiler-sync-warn")
        end
    end

    -- 3. Station yard & throat structures cache
    if Profiler.guiCacheYardLabel then
        if sum.yardStationCount == 0 then
            if sum.lastYardClearedAt ~= "" then
                setStyledText(Profiler.guiCacheYardLabel,
                    string.format("● [站场] 已由 App 自动清理（%s）", sum.lastYardClearedAt),
                    "railProfiler-sync-ok")
            else
                setStyledText(Profiler.guiCacheYardLabel,
                    "○ [站场] 无缓存（日常运行无拷贝开销）",
                    "railProfiler-sync-empty")
            end
        elseif sum.yardSynced then
            setStyledText(Profiler.guiCacheYardLabel,
                string.format("● [站场] %d站（%dm）· 已同步，可随时清空",
                    sum.yardStationCount, sum.yardRadiusM),
                "railProfiler-sync-ok")
        else
            setStyledText(Profiler.guiCacheYardLabel,
                string.format("● [站场] %d站（%dm）· 未同步（请在 App 导入）",
                    sum.yardStationCount, sum.yardRadiusM),
                "railProfiler-sync-warn")
        end
    end

    -- 4. Timetable import pending line/platform cache
    if Profiler.guiCachePendingLabel then
        if sum.pendingCount > 0 then
            setStyledText(Profiler.guiCachePendingLabel,
                string.format("● [待导线] %d条待导入 → 点右侧前往「线路导入」页", sum.pendingCount),
                "railProfiler-sync-warn")
        elseif sum.pendingClearedByImport then
            setStyledText(Profiler.guiCachePendingLabel,
                string.format("● [待导线] 已导入 %d条并自动清理（保存游戏生效）", sum.pendingLastImportedCount),
                "railProfiler-sync-ok")
        else
            setStyledText(Profiler.guiCachePendingLabel,
                "● [待导线] 无缓存（暂无或已同步后自动清理）",
                "railProfiler-sync-ok")
        end
    end
end

-- ================= Main 3-Tab Window =================

local function showMainWindow()
    if Profiler.guiWindow then
        if Profiler.guiWindow:isVisible() then
            Profiler.guiWindow:setVisible(false, true)
        else
            pcall(refreshLineTable)
            pcall(refreshPowerTab)
            pcall(refreshImportTab)
            pcall(refreshCacheStrip)
            syncRadiusToggleUI(Profiler.guiRadiusM)
            Profiler.guiWindow:setVisible(true, true)
        end
        return
    end

    local tabWidget = api.gui.comp.TabWidget.new("NORTH")
    tabWidget:addTab(makeText(TEXT.tab_profiler, "railProfiler-tab-title"), buildProfilerTabPage())
    tabWidget:addTab(makeText(TEXT.tab_power, "railProfiler-tab-title"), buildPowerTabPage())
    tabWidget:addTab(makeText(TEXT.tab_import, "railProfiler-tab-title"), buildImportTabPage())
    tabWidget:onCurrentChanged(function(idx)
        if idx == 0 then
            pcall(refreshLineTable)
            pcall(refreshCacheStrip)
            syncRadiusToggleUI(Profiler.guiRadiusM)
        elseif idx == 1 then
            pcall(refreshPowerTab)
        elseif idx == 2 then
            pcall(refreshImportTab)
        end
    end)
    Profiler.guiTabWidget = tabWidget

    local win = api.gui.comp.Window.new(TEXT.win_title, tabWidget)
    win:addHideOnCloseHandler()
    win:setMovable(true)
    win:setPinButtonVisible(true)
    win:setResizable(true)
    win:setSize(api.gui.util.Size.new(760, 700))
    win:setPosition(140, 40)
    Profiler.guiWindow = win

    pcall(refreshLineTable)
    pcall(refreshPowerTab)
    pcall(refreshImportTab)
    pcall(refreshCacheStrip)
end

-- ============================================================
-- Game Script Entry Point
-- ============================================================

function data()
    return {
        handleEvent = function(_, id, name, param)
            if id == "rail_profiler_cmd" then
                if name == "START" then
                    local ok, err = pcall(function() Profiler:startRecording(param) end)
                    if not ok then print("[RailProfiler] START error: " .. tostring(err)) end
                elseif name == "ADD_LINES" then
                    local ok, err = pcall(function() Profiler:addRecordingLines(param) end)
                    if not ok then print("[RailProfiler] ADD_LINES error: " .. tostring(err)) end
                elseif name == "STOP" then
                    local ok, err = pcall(function() Profiler:stopRecording() end)
                    if not ok then print("[RailProfiler] STOP error: " .. tostring(err)) end
                elseif name == "CLEAR" then
                    local ok, err = pcall(function() Profiler:clearCache() end)
                    if not ok then print("[RailProfiler] CLEAR error: " .. tostring(err)) end
                elseif name == "DELETE_SESSION" then
                    local idx = (type(param) == "table" and param.index) or 0
                    local ok, err = pcall(function() Profiler:deleteSession(idx) end)
                    if not ok then print("[RailProfiler] DELETE_SESSION error: " .. tostring(err)) end
                elseif name == "EXPORT_IDS" or name == "REFRESH_MAP" then
                    local ok, err = pcall(function() Profiler:collectStaticWorldData(false) end)
                    if not ok then print("[RailProfiler] " .. tostring(name) .. " error: " .. tostring(err)) end
                elseif name == "CLEAR_STATIONS_LINES" then
                    local ok, err = pcall(function() Profiler:clearStationsLinesCache() end)
                    if not ok then print("[RailProfiler] CLEAR_STATIONS_LINES error: " .. tostring(err)) end
                elseif name == "SCAN_STATIONS" then
                    local r = (type(param) == "table" and param.radiusM) or 600
                    local ok, err = pcall(function() Profiler:scanAllStationStructures(r) end)
                    if not ok then print("[RailProfiler] SCAN_STATIONS error: " .. tostring(err)) end
                elseif name == "CLEAR_STATIONS" then
                    local ok, err = pcall(function() Profiler:clearStationCache() end)
                    if not ok then print("[RailProfiler] CLEAR_STATIONS error: " .. tostring(err)) end
                elseif name == "MARK_LINES_IMPORTED" then
                    local keys = (type(param) == "table" and param.keys) or {}
                    local ok, err = pcall(function() Profiler:markLinesImported(keys) end)
                    if not ok then print("[RailProfiler] MARK_LINES_IMPORTED error: " .. tostring(err)) end
                elseif name == "CLEAR_PENDING_IMPORTS" then
                    local ok, err = pcall(function() Profiler:clearPendingImports() end)
                    if not ok then print("[RailProfiler] CLEAR_PENDING_IMPORTS error: " .. tostring(err)) end
                end
            end
        end,

        save = function()
            -- An empty map stays empty after collection. Its saved generation must
            -- prevent a second collection when a fresh script loads that snapshot.
            if (not Profiler.isRecording)
                and Profiler.savedData.stationsLinesGen == 0
                and (not Profiler.savedData.stationsLinesClearedByUser)
                and (next(Profiler.savedData.stations or {}) == nil)
                and (next(Profiler.savedData.lines or {}) == nil) then
                pcall(function() Profiler:collectStaticWorldData(true) end)
            end
            return Profiler.savedData
        end,

        load = function(loadedState)
            if loadedState and type(loadedState) == "table" then
                Profiler.savedData.version = loadedState.version or 4
                Profiler.savedData.cacheMetaRev = tonumber(loadedState.cacheMetaRev) or 0
                Profiler.savedData.sessionSeq = tonumber(loadedState.sessionSeq) or #(loadedState.sessions or {})
                Profiler.savedData.mapInfo = loadedState.mapInfo or {}
                Profiler.savedData.stations = loadedState.stations or {}
                Profiler.savedData.lines = loadedState.lines or {}
                Profiler.savedData.nodes = loadedState.nodes or {}
                Profiler.savedData.lineDetails = loadedState.lineDetails or {}
                Profiler.savedData.stationsLinesGen = tonumber(loadedState.stationsLinesGen) or 0
                Profiler.savedData.stationsSyncedGen = tonumber(loadedState.stationsSyncedGen) or 0
                Profiler.savedData.stationsSyncedAt = tostring(loadedState.stationsSyncedAt or "")
                Profiler.savedData.linesSyncedGen = tonumber(loadedState.linesSyncedGen) or 0
                Profiler.savedData.linesSyncedAt = tostring(loadedState.linesSyncedAt or "")
                Profiler.savedData.stationsLinesClearedByUser = (loadedState.stationsLinesClearedByUser == true)
                Profiler.savedData.sessions = loadedState.sessions or {}
                Profiler.savedData.lastSessionsClearedAt = tostring(loadedState.lastSessionsClearedAt or "")

                if type(loadedState.stationStructures) == "table" then
                    Profiler.savedData.stationStructures = loadedState.stationStructures
                    -- GUI load runs between clicks. The last scan only supplies the initial selection.
                    if not Profiler.guiRadiusSelectedByUser and type(loadedState.stationStructures.throatRadiusM) == "number" then
                        Profiler.guiRadiusM = loadedState.stationStructures.throatRadiusM
                    end
                end
                Profiler.savedData.stationStructuresGen = tonumber(loadedState.stationStructuresGen) or 0
                Profiler.savedData.stationStructuresSyncedGen = tonumber(loadedState.stationStructuresSyncedGen) or 0
                Profiler.savedData.stationStructuresSyncedAt = tostring(loadedState.stationStructuresSyncedAt or "")
                Profiler.savedData.lastYardClearedAt = tostring(loadedState.lastYardClearedAt or "")

                local pending = loadedState.pendingLineImports
                if type(pending) ~= "table" and type(loadedState.pendingCreateLines) == "table" then
                    pending = loadedState.pendingCreateLines
                end
                Profiler.savedData.pendingLineImports = type(pending) == "table" and pending or {}
                local rev = tonumber(loadedState.pendingImportRevision) or 0
                Profiler.savedData.pendingImportRevision = rev
                Profiler.savedData.pendingImportClearedByImport = (loadedState.pendingImportClearedByImport == true)
                Profiler.savedData.pendingImportLastImportedCount = tonumber(loadedState.pendingImportLastImportedCount) or 0

                -- Sync pending line imports into GUI thread ONLY when revision changes
                if Profiler.guiLoadedImportRev ~= rev then
                    Profiler.guiLoadedImportRev = rev
                    Profiler.guiPendingImports = {}
                    Profiler.guiPendingChecked = {}
                    for _, item in ipairs(Profiler.savedData.pendingLineImports) do
                        Profiler.guiPendingImports[#Profiler.guiPendingImports + 1] = item
                        local k = tostring(item.key or item.name or "")
                        Profiler.guiPendingChecked[k] = true
                    end
                    Profiler.guiSelectedImportKey = nil
                    if Profiler.guiWindow and Profiler.guiWindow:isVisible() then
                        pcall(refreshImportTab)
                    end
                    pcall(updateBarLabel)
                end

                -- Sync 4-cache summary into GUI thread ONLY when metadata key changes (O(1) on 5Hz ticks!)
                -- Use tostring() instead of %d so 64-bit / millisecond revision timestamps never overflow Lua 5.2 32-bit %d.
                local cacheKey = table.concat({
                    tostring(Profiler.savedData.cacheMetaRev),
                    tostring(#(Profiler.savedData.sessions or {})),
                    tostring(Profiler.savedData.stationsLinesGen),
                    tostring(Profiler.savedData.stationsSyncedGen),
                    tostring(Profiler.savedData.linesSyncedGen),
                    tostring(Profiler.savedData.stationStructuresGen),
                    tostring(Profiler.savedData.stationStructuresSyncedGen),
                    tostring(rev),
                    tostring(Profiler.savedData.pendingImportClearedByImport),
                    tostring(Profiler.savedData.lastSessionsClearedAt),
                    tostring(Profiler.savedData.lastYardClearedAt),
                }, "|")
                if Profiler.guiLoadedCacheKey ~= cacheKey then
                    Profiler.guiLoadedCacheKey = cacheKey
                    Profiler.guiCacheSummary = buildCacheSummaryFromState(Profiler.savedData)
                    if Profiler.guiWindow and Profiler.guiWindow:isVisible() then
                        pcall(refreshCacheStrip)
                        syncRadiusToggleUI(Profiler.guiRadiusM)
                    end
                end

                -- Migrate legacy v1 nested samples to compact CSV (only on pre-v2 saves)
                if (tonumber(loadedState.version) or 1) < 2 then
                    for _, sess in ipairs(Profiler.savedData.sessions) do
                        if type(sess) == "table" and type(sess.vehicles) == "table" then
                            for _, vdata in pairs(sess.vehicles) do
                                if type(vdata) == "table" and type(vdata.samples) == "table" then
                                    local rows = {}
                                    for _, r in ipairs(vdata.samples) do
                                        if type(r) == "table" and #r >= 9 then
                                            rows[#rows + 1] = string.format(
                                                "%.2f,%.2f,%.2f,%.2f,%.3f,%d,%d,%d,%d,%d,%d",
                                                r[1] or 0, r[2] or 0, r[3] or 0, r[4] or 0, r[5] or 0,
                                                r[6] or 0, r[7] or 0, r[8] or 0, r[9] or 0,
                                                r[10] or 0, r[11] or 0
                                            )
                                        end
                                    end
                                    vdata.csv = table.concat(rows, "\n")
                                    vdata.sampleCount = #rows
                                    vdata.samples = nil
                                end
                            end
                        end
                    end
                end
            end
        end,

        update = function()
            if Profiler.isRecording and Profiler.activeSession then
                local ok, err = pcall(function() Profiler:sampleSelectedLines() end)
                if not ok then print("[RailProfiler] Sample error: " .. tostring(err)) end
            end
        end,

        guiUpdate = function()
            if not Profiler.guiInitialized then
                local ok = pcall(function()
                    local gameInfoLayout = api.gui.util.getById("gameInfo"):getLayout()
                    if not gameInfoLayout then return end

                    local line = api.gui.comp.Component.new("VerticalLine")
                    local barBox = api.gui.comp.Component.new("railProfiler.barBtnBox")
                    local barLay = api.gui.layout.BoxLayout.new("HORIZONTAL")
                    barBox:setLayout(barLay)
                    local btnLabel = api.gui.comp.TextView.new(TEXT.bar_btn_idle)
                    local btnTagLabel = api.gui.comp.TextView.new("")
                    btnTagLabel:setStyleClassList({ "railProfiler-bar-idle" })
                    pcall(function() btnTagLabel:setVisible(false, true) end)
                    barLay:addItem(btnLabel)
                    barLay:addItem(btnTagLabel)
                    Profiler.guiBarLabel = btnLabel
                    Profiler.guiBarTagLabel = btnTagLabel

                    local btn = api.gui.comp.Button.new(barBox, true)
                    btn:onClick(function()
                        local okWin, errWin = pcall(showMainWindow)
                        if not okWin then
                            print("[RailProfiler] Window error: " .. tostring(errWin))
                            Profiler.guiWindow = nil
                        end
                    end)

                    gameInfoLayout:addItem(line)
                    gameInfoLayout:addItem(btn)
                    Profiler.guiInitialized = true
                    updateBarLabel()
                end)
                if not ok then
                    -- gameInfo bar not ready yet, retry next frame
                end
            end

            if #Profiler.pendingQueue > 0 then
                for _, req in ipairs(Profiler.pendingQueue) do
                    game.interface.sendScriptEvent("rail_profiler_cmd", req.cmd, req.param)
                end
                Profiler.pendingQueue = {}
            end
        end,
    }
end
