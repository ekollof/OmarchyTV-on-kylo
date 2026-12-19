-- News headlines (BBC World RSS over plain http; the TV fetch
-- stack cannot do modern TLS). Published as a detail-only pane
-- (logo menu > Widgets); the home row shows the first 3 panes.
local NEWS_URL = "http://feeds.bbci.co.uk/news/world/rss.xml"
local NEWS_TTL = 1800

local function clean_title(s)
  s = s:gsub("<!%[CDATA%[(.-)%]%]>", "%1")
  s = s:gsub("<[^>]*>", "")
  s = s:gsub("&amp;", "&"):gsub("&lt;", "<"):gsub("&gt;", ">")
       :gsub("&quot;", '"'):gsub("&#39;", "'"):gsub("&apos;", "'")
  s = s:gsub("%s+", " "):gsub("^%s+", ""):gsub("%s+$", "")
  if #s > 60 then
    s = s:sub(1, 60)
    while #s > 0 and s:byte(#s) >= 0x80 and s:byte(#s) <= 0xbf do
      s = s:sub(1, -2)
    end
  end
  return s
end

local function news_fetch()
  if oa.state.ns_pending then return end
  if oa.state.ns_at and os.time() - oa.state.ns_at < NEWS_TTL then return end
  oa.state.ns_pending = true
  local queued = pcall(oa.fetch, oa.state.ns_base or NEWS_URL, function(body, err)
    oa.state.ns_pending = nil
    if not body then
      oa.state.ns_err = err or "fetch failed"
      return
    end
    local idx = 0
    for title in body:gmatch("<title>(.-)</title>") do
      idx = idx + 1
      if idx > 1 and idx <= 5 then
        -- first <title> is the channel name, items follow
        local t = clean_title(title)
        if t ~= "" then oa.state["ns_t" .. (idx - 1)] = t end
      end
    end
    oa.state.ns_at = os.time()
    oa.state.ns_err = nil
  end)
  if not queued then oa.state.ns_pending = nil end
end

local function news_pane()
  if oa.state.ns_t1 then
    local lines = {}
    for i = 1, 4 do
      local t = oa.state["ns_t" .. i]
      if t then lines[#lines + 1] = t end
    end
    if #lines > 0 then
      oa.pane{ id = "news", title = "news", lines = lines }
      return
    end
  end
  if oa.state.ns_err then
    oa.pane{ id = "news", title = "news", lines = {
      { label = "status", value = "unavailable" },
      { label = "error",  value = tostring(oa.state.ns_err):sub(1, 40) },
    } }
  else
    oa.pane{ id = "news", title = "news", lines = {
      { label = "status", value = "loading..." },
    } }
  end
end

return { fetch = news_fetch, pane = news_pane }
