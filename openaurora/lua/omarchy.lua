-- OmarchyTV native widget panes (editable).
--
-- The ui.lua runtime is sandboxed: no shell, no sockets, no framebuffer or
-- device access. Regular-file reads (including /proc), os.date/time/clock,
-- and oa.fetch(http/https, callback) are available. Writes stay under
-- ui.lua.data. The native skin renders up to 3 panes in the home widget row;
-- native status boxes fill any slots a script leaves unused.
--
-- oa.pane{ id="...", title="...", lines={ ... } }
--   id      stable key, <= 31 bytes (defaults to title)
--   title   <= 23 bytes
--   lines   <= 8; each is a string or
--           { label="<=15 bytes", value="<=63 bytes", tone="up"|"down" }
-- A missing pane is not an error; call oa.pane again to update it.

local function first_line(path)
  local f = io.open(path, "r")
  if not f then return nil end
  local s = f:read("*l")
  f:close()
  return s
end

local function memory_used()
  local f = io.open("/proc/meminfo", "r")
  if not f then return "--" end
  local total, available = 0, 0
  for line in f:lines() do
    local key, value = line:match("^(%w+):%s+(%d+)")
    if key == "MemTotal" then total = tonumber(value) end
    if key == "MemAvailable" then available = tonumber(value) end
  end
  f:close()
  if not total or total == 0 then return "--" end
  return string.format("%d%% used", math.floor((total - available) * 100 / total))
end

local function uptime()
  local s = first_line("/proc/uptime")
  local secs = s and tonumber(s:match("^(%d+)")) or nil
  if not secs then return "--" end
  return string.format("%dh %02dm", math.floor(secs / 3600),
                       math.floor((secs % 3600) / 60))
end

-- Weather (Open-Meteo, no key; mirrors the reference fetchWeather()).
-- Edit the location here; oa.state.wx_base overrides the endpoint
-- (used by tests against a local fixture server).
local WX_CITY = "Heiloo"
local WX_LAT = 52.6069
local WX_LON = 4.7247
-- GeoIP approximation written by the boot hook (lat, lon, tz, city
-- lines in /buffer/oa-geo.txt); Heiloo defaults above when absent.
do
  local f = io.open("/buffer/oa-geo.txt", "r")
  if f then
    local lines = {}
    for line in f:lines() do lines[#lines + 1] = line end
    f:close()
    local lat, lon = tonumber(lines[1]), tonumber(lines[2])
    if lat and lon then
      WX_LAT, WX_LON = lat, lon
      if lines[4] and lines[4] ~= "" then WX_CITY = lines[4]:sub(1, 24) end
    end
  end
end
local WX_TTL = 3600
local WMO = { [0] = "clear", [1] = "mostly clear", [2] = "partly cloudy",
              [3] = "overcast", [45] = "fog", [51] = "drizzle",
              [61] = "rain", [71] = "snow", [80] = "showers",
              [95] = "thunderstorm" }

local function fmt_temp(c)
  if c == nil then return "--" end
  return string.format("%.0f°", c)
end

-- Temperatures are cached as integer tenths (oa.state rejects floats).
local function to_tenths(x)
  if x == nil then return nil end
  return math.floor(x * 10 + (x >= 0 and 0.5 or -0.5))
end

local function wx_num(pat, body)
  local v = body:match(pat)
  return tonumber(v)
end

local function weather_pane()
  -- oa.state values are restricted to bool/integer/string, so the
  -- cached reading lives in flat scalar fields, not a subtable.
  if oa.state.wx_t10 ~= nil then
    local cond = WMO[oa.state.wx_code] or "clear"
    oa.pane{ id = "weather", title = "weather", lines = {
      { label = "temp",  value = fmt_temp(oa.state.wx_t10 / 10) },
      { label = "cond",  value = WX_CITY .. " · " .. cond },
      { label = "range", value = "min " .. fmt_temp(oa.state.wx_min10 and oa.state.wx_min10 / 10) ..
                                 " · max " .. fmt_temp(oa.state.wx_max10 and oa.state.wx_max10 / 10) },
    } }
  elseif oa.state.wx_err then
    oa.pane{ id = "weather", title = "weather", lines = {
      { label = "status", value = "unavailable" },
      { label = "error",  value = tostring(oa.state.wx_err):sub(1, 40) },
    } }
  else
    oa.pane{ id = "weather", title = "weather", lines = {
      { label = "status", value = "loading..." },
    } }
  end
end

-- Temperatures are cached per location: if the GeoIP/default coords
-- moved (boot hook refresh, script edit), drop the stale reading.
local function to_4(x)
  return math.floor(x * 10000 + (x >= 0 and 0.5 or -0.5))
end

local function weather_fetch()
  local lat4, lon4 = to_4(WX_LAT), to_4(WX_LON)
  if oa.state.wx_lat4 ~= lat4 or oa.state.wx_lon4 ~= lon4 then
    oa.state.wx_lat4, oa.state.wx_lon4 = lat4, lon4
    oa.state.wx_at = nil
  end
  if oa.state.wx_pending then return end
  if oa.state.wx_at and os.time() - oa.state.wx_at < WX_TTL then return end
  oa.state.wx_pending = true
  -- http (not https): the TV fetch fallback is busybox wget, whose TLS
  -- stack cannot handshake with modern servers; curl hosts use https
  -- equally well via wx_base override. Public weather data, no secrets.
  local base = oa.state.wx_base or "http://api.open-meteo.com/v1/forecast"
  local url = base .. string.format(
    "?latitude=%.4f&longitude=%.4f" ..
    "&current=temperature_2m,weather_code" ..
    "&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1",
    WX_LAT, WX_LON)
  oa.fetch(url, function(body, err)
    oa.state.wx_pending = nil
    if not body then
      oa.state.wx_err = err or "fetch failed"
      return
    end
    local temp = wx_num('"temperature_2m":%s*(%-?%d+%.?%d*)', body)
    if not temp then
      oa.state.wx_err = "bad reply"
      return
    end
    oa.state.wx_t10 = to_tenths(temp)
    oa.state.wx_code = wx_num('"weather_code":%s*(%d+)', body) or 0
    oa.state.wx_min10 = to_tenths(wx_num('"temperature_2m_min":%s*%[%s*(%-?%d+%.?%d*)', body))
    oa.state.wx_max10 = to_tenths(wx_num('"temperature_2m_max":%s*%[%s*(%-?%d+%.?%d*)', body))
    oa.state.wx_at = os.time()
    oa.state.wx_err = nil
  end)
end

function oa_paint(skin)
  if skin ~= "omarchy" then return end

  local load = first_line("/proc/loadavg") or "--"
  oa.pane{ id = "system", title = "system", lines = {
    { label = "load",   value = load:sub(1, 40) },
    { label = "memory", value = memory_used() },
    { label = "uptime", value = uptime() },
  } }

  oa.pane{ id = "clock", title = "clock", lines = {
    { label = "date", value = os.date("%a %d %b") },
    { label = "time", value = os.date("%H:%M:%S") },
    { label = "zone", value = os.date("%Z") },
  } }

  weather_fetch()
  weather_pane()
end
