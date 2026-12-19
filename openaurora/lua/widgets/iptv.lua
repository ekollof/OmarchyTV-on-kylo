-- IPTV channels (M3U playlist). URL resolution order:
-- oa.state.iptv_url, then /buffer/openaurora/iptv.url (first
-- non-comment line), then IPTV_URL below. Selecting a channel
-- in the Widgets detail view plays it via oa-stream
-- (pane-line action "play:<url>"; urls over 250 bytes are
-- listed without an action). Plain http playlists/streams are
-- the reliable inputs (TV TLS is busybox-limited); .m3u8 HLS
-- playlists with TS segments also work.
--
-- Fetched channels are stored in lua-data/iptv-channels.txt
-- (name<TAB>group<TAB>url per line, capped at 128) instead of
-- oa.state keys: the state key budget (64) cannot hold per-channel
-- entries for real playlists, and the Lua sandbox io.write is
-- restricted to the ui.lua.data directory. Cinemarchy's IPTV
-- source reads the same file natively. Favourites (1-based
-- channel indices, one per line) live in lua-data/cine-favs.txt,
-- managed by the Cinemarchy screen (GREEN toggles).
local IPTV_URL = ""
do
  local f = io.open("/buffer/openaurora/iptv.url", "r")
  if f then
    for line in f:lines() do
      local t = line:gsub("^%s+", ""):gsub("%s+$", "")
      if t ~= "" and t:sub(1, 1) ~= "#" then
        IPTV_URL = t
        break
      end
    end
    f:close()
  end
end
local IPTV_TTL = 3600
local CHAN_FILE = "/buffer/openaurora/lua-data/iptv-channels.txt"
local FAV_FILE = "/buffer/openaurora/lua-data/cine-favs.txt"

local function read_favs()
  local favs = {}
  local f = io.open(FAV_FILE, "r")
  if f then
    for line in f:lines() do
      local n = tonumber(line)
      if n then favs[n] = true end
    end
    f:close()
  end
  return favs
end

local function iptv_fetch()
  local url = oa.state.iptv_url or IPTV_URL
  if not url or url == "" then return end
  if oa.state.iv_pending then return end
  local cf = io.open(CHAN_FILE, "r")
  local have_file = cf ~= nil
  if cf then cf:close() end
  if have_file and oa.state.iv_at and os.time() - oa.state.iv_at < IPTV_TTL
     and oa.state.iv_src == url then return end
  oa.state.iv_pending = true
  local queued = pcall(oa.fetch, url, function(body, err)
    oa.state.iv_pending = nil
    if not body then
      oa.state.iv_err = err or "fetch failed"
      return
    end
    local chans = {}
    local name, grp = nil, ""
    for line in body:gmatch("[^\r\n]+") do
      if line:sub(1, 7) == "#EXTINF" then
        local nm = line:match(",(.+)$")
        name = nm and nm:gsub("^%s+", "") or nil
        grp = line:match('group%-title="([^"]*)"') or ""
      elseif line:sub(1, 1) ~= "#" and name then
        chans[#chans + 1] = { name, grp, line }
        name = nil
      end
    end
    local f = io.open(CHAN_FILE, "w")
    if f then
      for i, ch in ipairs(chans) do
        if i > 128 then break end
        local nm = ch[1]:gsub("\t", " "):sub(1, 60)
        local gp = ch[2]:gsub("\t", " "):sub(1, 31)
        local uu = #ch[3] <= 250 and ch[3] or ""
        f:write(nm .. "\t" .. gp .. "\t" .. uu .. "\n")
      end
      f:close()
    end
    oa.state.iv_n = #chans
    oa.state.iv_src = url
    oa.state.iv_at = os.time()
    oa.state.iv_err = nil
  end)
  -- oa.fetch raises when its table is full; without this the pending
  -- flag would stick and the widget would never retry.
  if not queued then oa.state.iv_pending = nil end
end

local function iptv_pane()
  local url = oa.state.iptv_url or IPTV_URL
  if not url or url == "" then
    oa.pane{ id = "iptv", title = "iptv", lines = {
      { label = "source", value = "not configured" },
      { label = "set", value = "oa.state.iptv_url" },
    } }
    return
  end
  local lines = {}
  local f = io.open(CHAN_FILE, "r")
  if f then
    local favs = read_favs()
    local i = 0
    for line in f:lines() do
      i = i + 1
      if #lines >= 8 then break end
      local nm, gp, uu = line:match("^([^\t]*)\t([^\t]*)\t(.*)$")
      if nm then
        local ln = { label = (favs[i] and "* " or "") .. nm:sub(1, 15),
                     value = gp ~= "" and gp or "Live" }
        if uu and uu ~= "" then ln.action = "play:" .. uu end
        lines[#lines + 1] = ln
      end
    end
    f:close()
  end
  if #lines > 0 then
    oa.pane{ id = "iptv", title = "iptv", lines = lines }
    return
  end
  if oa.state.iv_err then
    oa.pane{ id = "iptv", title = "iptv", lines = {
      { label = "status", value = "unavailable" },
      { label = "error",  value = tostring(oa.state.iv_err):sub(1, 40) },
    } }
  else
    oa.pane{ id = "iptv", title = "iptv", lines = {
      { label = "status", value = "loading..." },
    } }
  end
end

return { fetch = iptv_fetch, pane = iptv_pane }
