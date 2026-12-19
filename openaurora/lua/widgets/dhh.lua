-- @dhh37 videos via the host yt-dlp resolver (tools/yt-resolver).
-- The TV cannot run yt-dlp (no Python; busybox TLS cannot reach
-- YouTube), so the resolver service on a LAN host lists the
-- channel and remuxes a best-MP4 stream to MPEG-TS on /play.
-- Base URL resolution order: oa.state.dhh_base, then the first
-- non-comment line of /buffer/openaurora/dhh.url, then DH_BASE.
-- Videos are stored in lua-data/dhh-channels.txt (id<TAB>title),
-- the same file the Cinemarchy @dhh37 source reads natively.
local DH_BASE = "http://192.168.178.108:8780"
do
  local f = io.open("/buffer/openaurora/dhh.url", "r")
  if f then
    for line in f:lines() do
      local t = line:gsub("^%s+", ""):gsub("%s+$", "")
      if t ~= "" and t:sub(1, 1) ~= "#" then
        DH_BASE = t:gsub("/+$", "")
        break
      end
    end
    f:close()
  end
end
local DH_TTL = 600
local CHAN_FILE = "/buffer/openaurora/lua-data/dhh-channels.txt"

local function dh_base()
  local b = oa.state.dhh_base or DH_BASE
  return (b:gsub("/+$", ""))
end

local function dhh_fetch()
  local base = dh_base()
  if not base or base == "" then return end
  if oa.state.dh_pending then return end
  if oa.state.dh_at and os.time() - oa.state.dh_at < DH_TTL
     and oa.state.dh_src == base then return end
  oa.state.dh_pending = true
  local queued = pcall(oa.fetch, base .. "/list", function(body, err)
    oa.state.dh_pending = nil
    if not body then
      oa.state.dh_err = err or "fetch failed"
      return
    end
    local n = 0
    local f = io.open(CHAN_FILE, "w")
    if f then
      for line in body:gmatch("[^\r\n]+") do
        local id, title = line:match("^([^\t]+)\t(.*)$")
        if id and n < 128 then
          n = n + 1
          f:write(id .. "\t" .. title:gsub("\t", " "):sub(1, 80) .. "\n")
        end
      end
      f:close()
    end
    oa.state.dh_n = n
    oa.state.dh_src = base
    oa.state.dh_at = os.time()
    oa.state.dh_err = nil
  end)
  if not queued then oa.state.dh_pending = nil end
end

local function dhh_pane()
  local lines = {}
  local f = io.open(CHAN_FILE, "r")
  if f then
    local base = dh_base()
    for line in f:lines() do
      if #lines >= 8 then break end
      local id, title = line:match("^([^\t]+)\t(.*)$")
      if id then
        lines[#lines + 1] = { label = title:sub(1, 15), value = "play",
                              action = "play:" .. base .. "/play?id=" .. id }
      end
    end
    f:close()
  end
  if #lines > 0 then
    oa.pane{ id = "dhh", title = "dhh", lines = lines }
  elseif oa.state.dh_err then
    oa.pane{ id = "dhh", title = "dhh", lines = {
      { label = "status", value = "unavailable" },
      { label = "error",  value = tostring(oa.state.dh_err):sub(1, 40) },
    } }
  else
    oa.pane{ id = "dhh", title = "dhh", lines = {
      { label = "status", value = "loading..." },
    } }
  end
end

return { fetch = dhh_fetch, pane = dhh_pane }
