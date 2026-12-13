require "tableutil"
local ssu = require "stylesheetutil"

-- Default TF2 line colors
local defaultColors = {
    { 0.96, 0.19, 0.21 },
    { 1.00, 0.93, 0.13 },
    { 0.40, 0.87, 0.25 },
    { 0.27, 0.69, 1.00 },
    { 0.79, 0.30, 0.81 },
    { 0.92, 0.46, 0.15 },
    { 0.54, 0.31, 0.15 },
    { 0.00, 0.43, 0.12 },
    { 0.16, 0.31, 0.57 },
    { 0.37, 0.17, 0.53 },
    { 0.83, 0.39, 0.44 },
    { 0.84, 0.64, 0.30 },
    { 0.71, 0.83, 0.40 },
    { 0.40, 0.82, 0.65 },
    { 0.62, 0.54, 0.82 },
    { 0.49, 0.16, 0.29 },
    { 0.34, 0.32, 0.24 },
    { 0.47, 0.52, 0.21 },
    { 0.07, 0.56, 0.60 },
    { 0.40, 0.25, 0.83 },
}

local function makeColorKey(r, g, b)
    return string.format("%03.0f%03.0f%03.0f", r * 100, g * 100, b * 100)
end

function data()
    local result = {}
    local a = ssu.makeAdder(result)

    a("!railProfiler-root", {
        padding = { 8, 14, 8, 14 },
    })

    a("!railProfiler-tab-title", {
        padding = { 4, 10, 4, 10 },
        fontSize = 16,
    })

    a("!railProfiler-section", {
        padding = { 6, 4, 4, 4 },
        fontSize = 17,
        color = { 0.96, 0.97, 1.0, 1.0 },
    })

    a("!railProfiler-guide", {
        padding = { 4, 6, 4, 6 },
        margin = { 0, 0, 4, 0 },
        fontSize = 15,
    })

    a("!railProfiler-text", {
        padding = { 2, 4, 2, 4 },
        fontSize = 15,
    })

    a("!railProfiler-btn-text", {
        padding = { 2, 8, 2, 8 },
        fontSize = 15,
    })

    a("!railProfiler-bar", {
        margin = { 3, 0, 3, 0 },
    })

    a("!railProfiler-status", {
        padding = { 4, 6, 4, 6 },
        margin = { 2, 0, 2, 0 },
        fontSize = 15,
    })

    a("!railProfiler-status-rec", {
        padding = { 4, 6, 4, 6 },
        margin = { 2, 0, 2, 0 },
        fontSize = 15,
        color = { 0.35, 0.92, 0.45, 1.0 },
    })

    a("!railProfiler-status-err", {
        padding = { 4, 6, 4, 6 },
        margin = { 2, 0, 2, 0 },
        fontSize = 15,
        color = { 1.0, 0.34, 0.32, 1.0 },
    })

    a("!railProfiler-rec-btn-active", {
        padding = { 2, 8, 2, 8 },
        fontSize = 15,
        color = { 0.35, 0.92, 0.45, 1.0 },
    })

    a("!railProfiler-bar-idle", {
        padding = { 0, 0, 0, 0 },
    })

    a("!railProfiler-bar-rec", {
        padding = { 0, 0, 0, 0 },
        color = { 0.35, 0.92, 0.45, 1.0 },
    })

    a("!railProfiler-bar-pending", {
        padding = { 0, 0, 0, 0 },
        color = { 1.0, 0.82, 0.30, 1.0 },
    })

    a("!railProfiler-veh-warn", {
        padding = { 2, 4, 2, 4 },
        fontSize = 15,
        color = { 1.0, 0.42, 0.38, 1.0 },
    })

    a("!railProfiler-line-locked", {
        padding = { 2, 4, 2, 4 },
        fontSize = 15,
        color = { 0.56, 0.60, 0.66, 1.0 },
    })

    a("!railProfiler-detail", {
        padding = { 8, 10, 8, 10 },
        fontSize = 15,
    })

    a("!railProfiler-radius-selected", {
        padding = { 3, 8, 3, 8 },
        fontSize = 15,
        color = { 0.42, 0.86, 1.0, 1.0 },
    })

    a("!railProfiler-radius-btn-on", {
        padding = { 3, 10, 3, 10 },
        fontSize = 15,
        color = { 0.42, 0.92, 1.0, 1.0 },
        backgroundColor = { 0.10, 0.34, 0.48, 0.92 },
    })

    a("!railProfiler-radius-btn-off", {
        padding = { 3, 10, 3, 10 },
        fontSize = 15,
        color = { 0.82, 0.85, 0.90, 1.0 },
    })

    -- Cache sync status colors (high contrast on TF2 dark UI)
    a("!railProfiler-sync-ok", {
        padding = { 2, 6, 2, 6 },
        fontSize = 15,
        color = { 0.35, 0.92, 0.45, 1.0 },
    })

    a("!railProfiler-sync-warn", {
        padding = { 2, 6, 2, 6 },
        fontSize = 15,
        color = { 1.0, 0.42, 0.38, 1.0 },
    })

    a("!railProfiler-sync-empty", {
        padding = { 2, 6, 2, 6 },
        fontSize = 15,
        color = { 0.72, 0.76, 0.82, 1.0 },
    })

    a("!railProfiler-cache-card", {
        padding = { 4, 8, 4, 8 },
        margin = { 3, 0, 3, 0 },
        backgroundColor = { 0.14, 0.16, 0.20, 0.78 },
    })

    a("!railProfiler-cache-title", {
        padding = { 1, 4, 2, 4 },
        fontSize = 15,
        color = { 0.92, 0.95, 1.0, 1.0 },
    })

    a("!railProfiler-cache-row", {
        margin = { 1, 0, 1, 0 },
    })

    a("!railProfiler-linecolour", {
        padding = { 0, 4, 0, 4 },
        fontSize = 24,
    })

    a("railProfiler-linecolour-default", {
        color = { 0.8, 0.8, 0.8, 1.0 },
    })

    local registered = {}

    for _, c in ipairs(defaultColors) do
        local key = makeColorKey(c[1], c[2], c[3])
        if not registered[key] then
            registered[key] = true
            a("railProfiler-linecolour-" .. key, {
                color = { c[1], c[2], c[3], 1.0 },
            })
        end
    end

    local steps = { 0.0, 0.2, 0.4, 0.6, 0.8, 1.0 }
    for _, r in ipairs(steps) do
        for _, g in ipairs(steps) do
            for _, b in ipairs(steps) do
                local key = makeColorKey(r, g, b)
                if not registered[key] then
                    registered[key] = true
                    a("railProfiler-linecolour-" .. key, {
                        color = { r, g, b, 1.0 },
                    })
                end
            end
        end
    end

    return result
end
