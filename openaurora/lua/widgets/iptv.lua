-- IPTV channels (M3U playlist). URL resolution order:
-- oa.state.iptv_url, then /buffer/openaurora/iptv.url (first
-- non-comment line), then IPTV_URL below. Selecting a channel
-- in the Widgets detail view plays it via oa-stream
-- (pane-line action "play:<url>"; urls over 250 bytes are
-- listed without an action). Plain http playlists/streams are
-- the reliable inputs (TV TLS is busybox-limited); .m3u8 HLS
-- playlists with TS segments also work.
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

local function iptv_fetch()
  local url = oa.state.iptv_url or IPTV_URL
  if not url or url == "" then return end
  if oa.state.iv_pending then return end
  if oa.state.iv_at and os.time() - oa.state.iv_at < IPTV_TTL
     and oa.state.iv_src == url then return end
  oa.state.iv_pending = true
  local queued = pcall(oa.fetch, url, function(body, err)
    oa.state.iv_pending = nil
    if not body then
      oa.state.iv_err = err or "fetch failed"
      return
    end
    local n = 0
    local name = nil
    for line in body:gmatch("[^\r\n]+") do
      if line:sub(1, 7) == "#EXTINF" then
        local nm = line:match(",(.+)$")
        name = nm and nm:gsub("^%s+", "") or nil
      elseif line:sub(1, 1) ~= "#" and name then
        n = n + 1
        if n <= 32 and #line <= 250 then
          oa.state["iv_t" .. n] = name:sub(1, 60)
          oa.state["iv_u" .. n] = line
        end
        name = nil
      end
    end
    oa.state.iv_n = n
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
  local n = oa.state.iv_n or 0
  if n > 0 then
    local lines = {}
    for i = 1, math.min(n, 8) do
      local t = oa.state["iv_t" .. i]
      local u = oa.state["iv_u" .. i]
      if t then
        local ln = { label = t:sub(1, 15), value = "play" }
        if u and #u <= 250 then ln.action = "play:" .. u end
        lines[#lines + 1] = ln
      end
    end
    if #lines > 0 then
      oa.pane{ id = "iptv", title = "iptv", lines = lines }
      return
    end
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
