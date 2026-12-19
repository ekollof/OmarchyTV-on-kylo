-- Cinemarchy launcher pane: each line opens the fullscreen
-- Cinemarchy screen at a source (ui_omarchy "cine:<source>" pane
-- actions, see docs/LUA.md). The IPTV line reports the channel
-- count cached by widgets/iptv.lua in oa.state.
local function cinemarchy_pane()
  local n = oa.state.iv_n or 0
  local iptv_value = n > 0 and (n .. " channels") or "channels"
  if oa.state.iv_err then iptv_value = "unavailable" end
  oa.pane{ id = "cinemarchy", title = "cinemarchy", lines = {
    { label = "@dhh37",         value = "videos",  action = "cine:dhh" },
    { label = "Live TV",        value = "inputs",  action = "cine:live" },
    { label = "IPTV",           value = iptv_value, action = "cine:iptv" },
    { label = "Streaming",      value = "apps",    action = "cine:stream" },
    { label = "Queue",          value = "up-next", action = "cine:queue" },
    { label = "Player & tools", value = "saver",   action = "cine:tools" },
  } }
end

return { pane = cinemarchy_pane }
