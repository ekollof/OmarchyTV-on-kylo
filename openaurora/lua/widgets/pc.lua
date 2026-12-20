-- omarchy-pc:// companion (tools/pc-companion/pc_service.py):
-- fetches the folder listing for oa.state.pc_path from the PC
-- companion and stores it in lua-data/pc-list.txt (header
-- "#<TAB>path", then D/F TSV lines) for the native Cinemarchy
-- PC source. Base URL resolution order: oa.state.pc_base, then
-- the first non-comment line of /buffer/openaurora/pc.url, then
-- PC_BASE. Navigation is driven by the native side writing
-- oa.state.pc_path + clearing pc_at via the REPL eval file.
local PC_BASE = "http://192.168.178.108:8781"
do
  local f = io.open("/buffer/openaurora/pc.url", "r")
  if f then
    for line in f:lines() do
      local t = line:gsub("^%s+", ""):gsub("%s+$", "")
      if t ~= "" and t:sub(1, 1) ~= "#" then
        PC_BASE = t:gsub("/+$", "")
        break
      end
    end
    f:close()
  end
end
local PC_TTL = 60
local LIST_FILE = "/buffer/openaurora/lua-data/pc-list.txt"

local function pc_base()
  local b = oa.state.pc_base or PC_BASE
  return (b:gsub("/+$", ""))
end

local function urlenc(s)
  return (s:gsub("([^%w%-%._~/])", function(c)
    return string.format("%%%02X", string.byte(c))
  end))
end

local function pc_fetch()
  local base = pc_base()
  local path = oa.state.pc_path or ""
  if not base or base == "" then return end
  if oa.state.pc_pending then return end
  if oa.state.pc_at and os.time() - oa.state.pc_at < PC_TTL
     and oa.state.pc_src == path and oa.state.pc_base_at == base then
    return
  end
  oa.state.pc_pending = true
  local queued = pcall(oa.fetch, base .. "/list?path=" .. urlenc(path),
    function(body, err)
      oa.state.pc_pending = nil
      if not body then
        oa.state.pc_err = err or "fetch failed"
        return
      end
      local n = 0
      local f = io.open(LIST_FILE, "w")
      if f then
        for line in body:gmatch("[^\r\n]+") do
          local hd = line:match("^#\t(.*)$")
          if hd ~= nil then
            f:write("#\t" .. hd:gsub("\t", " "):sub(1, 200) .. "\n")
          else
            local d, name, p = line:match("^(D)\t([^\t]+)\t(.*)$")
            local name2, p2, kind = line:match("^F\t([^\t]+)\t([^\t]+)\t([^\t]+)\t")
            if d and n < 256 then
              n = n + 1
              f:write("D\t" .. name:gsub("\t", " "):sub(1, 80) .. "\t"
                      .. p:gsub("\t", " "):sub(1, 200) .. "\n")
            elseif name2 and n < 256 then
              n = n + 1
              f:write("F\t" .. name2:gsub("\t", " "):sub(1, 80) .. "\t"
                      .. p2:gsub("\t", " "):sub(1, 200) .. "\t"
                      .. kind .. "\n")
            end
          end
        end
        f:close()
      end
      oa.state.pc_n = n
      oa.state.pc_src = path
      oa.state.pc_base_at = base
      oa.state.pc_at = os.time()
      oa.state.pc_err = nil
    end)
  if not queued then oa.state.pc_pending = nil end
end

local function pc_pane()
  local lines = {}
  local f = io.open(LIST_FILE, "r")
  if f then
    local base = pc_base()
    for line in f:lines() do
      if #lines >= 8 then break end
      local name, p, kind = line:match("^F\t([^\t]+)\t([^\t]+)\t([^\t]+)$")
      if name and kind == "video" then
        lines[#lines + 1] = { label = name:sub(1, 15), value = "play",
                              action = "play:" .. base .. "/play/"
                                .. urlenc(p) }
      end
    end
    f:close()
  end
  if #lines > 0 then
    oa.pane{ id = "pc", title = "pc", lines = lines }
  elseif oa.state.pc_err then
    oa.pane{ id = "pc", title = "pc", lines = {
      { label = "status", value = "unavailable" },
      { label = "error",  value = tostring(oa.state.pc_err):sub(1, 40) },
    } }
  else
    oa.pane{ id = "pc", title = "pc", lines = {
      { label = "status", value = "loading..." },
    } }
  end
end

return { fetch = pc_fetch, pane = pc_pane }
