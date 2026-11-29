-- SPDX-License-Identifier: AGPL-3.0-only
-- Load with dofile, then pass the target MediaTrack and REAPER FX index.
local alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local values = {}
for i = 1, #alphabet do values[alphabet:byte(i)] = i - 1 end

return function(track, fx)
    if not track or reaper.TrackFX_GetOffline(track, fx) then
        return nil, "Target track/online FX unavailable"
    end
    local ok, chunk = reaper.TrackFX_GetNamedConfigParm(track, fx, "vst_chunk")
    if not ok then return nil, "Cannot read live FX state" end
    local window = ""
    for i = 1, #chunk - 3, 4 do
        local a, b, c, d = chunk:byte(i, i + 3)
        a, b, c, d = values[a], values[b], values[c] or 0, values[d] or 0
        if not a or not b then return nil, "Invalid FX state" end
        window = window .. string.char((a << 2) | (b >> 4), ((b & 15) << 4) | (c >> 2), ((c & 3) << 6) | d)
        if #window >= 512 or i + 7 > #chunk then
            local id = window:match('<SoundFontMCP%s+[^>]-sf2paletteInstanceId="([0-9a-f]+)"')
            if id and #id == 32 then return id end
            window = window:sub(-160)
        end
    end
    return nil, "Live SF2Palette instance ID unavailable"
end
