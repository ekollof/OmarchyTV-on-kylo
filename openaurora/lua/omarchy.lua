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
--
-- Widgets live in widgets/*.lua (same directory; restricted
-- dofile) and return { fetch=..., pane=... } tables.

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

local weather = dofile("widgets/weather.lua")
local news = dofile("widgets/news.lua")
local iptv = dofile("widgets/iptv.lua")
local cinemarchy = dofile("widgets/cinemarchy.lua")
local dhh = dofile("widgets/dhh.lua")
local pc = dofile("widgets/pc.lua")

-- Isolate widget failures: one bad widget must not abort the
-- whole paint hook (the host catches script errors too, but
-- per-widget pcall keeps the other panes publishing).
local function safe(name, fn)
  local ok, err = pcall(fn)
  if not ok then print(name .. ": " .. tostring(err)) end
end

-- Component status via the gated aurora control bridge
-- (ui.lua.control=1 read-only queries; see docs/LUA.md). Polled
-- on a 5 s periodic timer into locals (oa.state key budget is
-- precious); values render in the system pane at next paint.
local aur = { source = "--", audio = "--", host = nil }
local aur_armed = false
local function aur_poll_once()
  if oa.host then
    local okh, h = pcall(oa.host)
    if okh and type(h) == "table" then aur.host = h end
  end
  if type(aurora) ~= "table" or type(aurora.mode) ~= "function" then
    return
  end
  if aurora.mode() < 1 then return end
  local r, ok = aurora.query("source-state")
  if ok and r then
    local t = r:match("type (%-?%d+)")
    if t then aur.source = "type " .. t end
  end
  local r2, ok2 = aurora.query("audio-state")
  if ok2 and r2 then
    local v = r2:match("volume (%-?%d+)")
    if v then aur.audio = "vol " .. v end
  end
end
local function aur_arm()
  if aur_armed then return end
  aur_armed = true
  aur_poll_once()
  oa.every(5000, function() pcall(aur_poll_once) end)
  print("omarchy: aurora poll armed")
end

function oa_paint(skin)
  if skin ~= "omarchy" then return end
  aur_arm()

  local load = first_line("/proc/loadavg") or "--"
  local hs = aur.host
  oa.pane{ id = "system", title = "system", lines = {
    { label = "load",   value = hs and hs.load1 >= 0
        and string.format("%.2f", hs.load1 / 100) or load:sub(1, 40) },
    { label = "cpu",    value = hs and hs.cpu_pct >= 0
        and (hs.cpu_pct // 10) .. "%" or "--" },
    { label = "memory", value = hs and hs.mem_used_pct >= 0
        and (hs.mem_used_pct // 10) .. "%" or memory_used() },
    { label = "disk",   value = hs and hs.disk_buffer_pct >= 0
        and (hs.disk_buffer_pct // 10) .. "%" or "--" },
    { label = "uptime", value = uptime() },
    { label = "source", value = aur.source },
    { label = "audio",  value = aur.audio },
  } }

  -- World clocks from UTC epoch (DST approximated by month:
  -- London/New York offsets flip with northern-hemisphere DST,
  -- Tokyo has none).
  local now = os.time()
  local mon = tonumber(os.date("!%m", now)) or 1
  local summer = mon >= 4 and mon <= 10
  oa.pane{ id = "clock", title = "clock", lines = {
    { label = "date", value = os.date("%a %d %b") },
    { label = "time", value = os.date("%H:%M:%S") },
    { label = "zone", value = os.date("%Z") },
    { label = "London",   value = os.date("!%H:%M", now + (summer and 3600 or 0)) },
    { label = "New York", value = os.date("!%H:%M", now + (summer and -14400 or -18000)) },
    { label = "Tokyo",    value = os.date("!%H:%M", now + 32400) },
  } }

  safe("weather.fetch", weather.fetch)
  safe("news.fetch", news.fetch)
  safe("iptv.fetch", iptv.fetch)
  safe("dhh.fetch", dhh.fetch)
  safe("pc.fetch", pc.fetch)
  -- Home row shows the first 3 panes (system/clock/weather);
  -- news and iptv are reached via logo menu > Widgets.
  safe("weather.pane", weather.pane)
  safe("news.pane", news.pane)
  safe("iptv.pane", iptv.pane)
  safe("cinemarchy.pane", cinemarchy.pane)
  safe("dhh.pane", dhh.pane)
  safe("pc.pane", pc.pane)
end
