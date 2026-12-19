-- Weather widget (Open-Meteo, no key; mirrors the reference fetchWeather()).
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

-- Daily forecast arrays ("key":[v,...]) parsed positionally.
local function wx_daily(body, key)
  local seg = body:match('"' .. key .. '":%s*%[(.-)%]')
  local out = {}
  if not seg then return out end
  for num in seg:gmatch("%-?%d+%.?%d*") do out[#out + 1] = tonumber(num) end
  return out
end

local function wx_daily_dates(body)
  local seg = body:match('"time":%s*%[(.-)%]')
  local out = {}
  if not seg then return out end
  for d in seg:gmatch("%d%d%d%d%-%d%d%-%d%d") do out[#out + 1] = d end
  return out
end

local function weekday_of(ds)
  local y, m, d = ds:match("(%d+)%-(%d+)%-(%d+)")
  if not y then return "" end
  local t = os.time({ year = tonumber(y), month = tonumber(m),
                      day = tonumber(d) })
  return t and os.date("%a", t) or ""
end

local function weather_pane()
  -- oa.state values are restricted to bool/integer/string, so the
  -- cached reading lives in flat scalar fields, not a subtable.
  if oa.state.wx_t10 ~= nil then
    local cond = WMO[oa.state.wx_code] or "clear"
    local lines = {
      { label = "temp",  value = fmt_temp(oa.state.wx_t10 / 10) },
      { label = "cond",  value = WX_CITY .. " · " .. cond },
      { label = "range", value = "min " .. fmt_temp(oa.state.wx_min10 and oa.state.wx_min10 / 10) ..
                                 " · max " .. fmt_temp(oa.state.wx_max10 and oa.state.wx_max10 / 10) },
    }
    -- Days 2-5 (cached by weather_fetch): home box clips extra
    -- lines; the Widgets detail view shows all of them.
    for i = 2, 5 do
      local mn, mx = oa.state["wx_dm" .. i], oa.state["wx_dM" .. i]
      if mn ~= nil and mx ~= nil then
        lines[#lines + 1] = {
          label = oa.state["wx_dw" .. i] or ("+" .. (i - 1)),
          value = fmt_temp(mn / 10) .. " / " .. fmt_temp(mx / 10) ..
                  " " .. (WMO[oa.state["wx_dc" .. i]] or "clear"),
        }
      end
    end
    oa.pane{ id = "weather", title = "weather", lines = lines }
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
    "&daily=temperature_2m_max,temperature_2m_min,weather_code" ..
    "&timezone=auto&forecast_days=5",
    WX_LAT, WX_LON)
  local queued = pcall(oa.fetch, url, function(body, err)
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
    local dmin, dmax = wx_daily(body, "temperature_2m_min"),
                       wx_daily(body, "temperature_2m_max")
    local dcodes, ddates = wx_daily(body, "weather_code"),
                           wx_daily_dates(body)
    for i = 2, 5 do
      if dmin[i] ~= nil and dmax[i] ~= nil then
        oa.state["wx_dm" .. i] = to_tenths(dmin[i])
        oa.state["wx_dM" .. i] = to_tenths(dmax[i])
      end
      if dcodes[i] ~= nil then oa.state["wx_dc" .. i] = dcodes[i] end
      if ddates[i] then oa.state["wx_dw" .. i] = weekday_of(ddates[i]) end
    end
    oa.state.wx_at = os.time()
    oa.state.wx_err = nil
  end)
  if not queued then oa.state.wx_pending = nil end
end

return { fetch = weather_fetch, pane = weather_pane }
