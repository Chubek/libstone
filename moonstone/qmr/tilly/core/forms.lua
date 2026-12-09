-- Tilly form provider for the operations missing from its declarative
-- stdlib: byte scanning, typed source nodes, and generation of Lua chunks.
local MAX_BUNDLE = 2 * 1024 * 1024
local MAX_TEMPLATE = 1024 * 1024
local MAX_COMPILED = 2 * 1024 * 1024
local MAX_MAP = 2 * 1024 * 1024
local MAX_FILES = 128
local MAX_NODES = 40000

local function is_space(c)
  return c == 32 or c == 9 or c == 10 or c == 13
end
local function starts(s, pos, token)
  return s:sub(pos, pos + #token - 1) == token
end
local function trim_span(s, first, last)
  while first <= last and is_space(s:byte(first)) do first = first + 1 end
  while last >= first and is_space(s:byte(last)) do last = last - 1 end
  return first, last
end

local function good_key(key)
  if key == "" or #key > 4096 or key:find("[%z\1-\31\127\\]") or
      key:sub(1,1) == "/" or key:sub(-1) == "/" or key:find("//",1,true) then return false end
  for component in key:gmatch("[^/]+") do
    if component == "." or component == ".." then return false end
  end
  return true
end
local function integer(text, high)
  assert(#text > 0 and #text < 12 and text:match("^%d+$"), "QMR_BUNDLE: invalid count")
  local n = tonumber(text)
  assert(n and n <= high, "QMR_BUNDLE: count limit exceeded")
  return n
end

local function unpack_bundle(bundle)
  assert(#bundle <= MAX_BUNDLE, "QMR_SIZE: bundle exceeds input limit")
  local at = 1
  local function line()
    local past = assert(bundle:find("\n", at, true), "QMR_BUNDLE: truncated header")
    local text = bundle:sub(at, past - 1)
    at = past + 1
    return text
  end
  assert(line() == "QMRB1", "QMR_BUNDLE: unsupported version")
  local codec = line()
  assert(codec == "html" or codec == "plain" or codec == "json" or codec == "xml",
    "QMR_BUNDLE: unknown codec")
  local max_output = integer(line(), 64 * 1024 * 1024)
  local main = line()
  assert(good_key(main), "QMR_BUNDLE: invalid main key")
  local files, order = {}, {}
  while at <= #bundle do
    local key = line()
    assert(good_key(key) and files[key] == nil, "QMR_BUNDLE: invalid or repeated source key")
    assert(#order < MAX_FILES, "QMR_BUNDLE: too many templates")
    local n = integer(line(), MAX_TEMPLATE)
    assert(bundle:sub(at + n, at + n) == "\n", "QMR_BUNDLE: truncated source payload")
    files[key] = bundle:sub(at, at + n - 1)
    order[#order + 1] = key
    at = at + n + 1
  end
  assert(files[main], "QMR_BUNDLE: main template is missing")
  table.sort(order)
  return codec, max_output, main, files, order
end

local function long_bracket(s, first)
  if s:byte(first) ~= 91 then return nil end
  local last = first + 1
  while s:byte(last) == 61 do last = last + 1 end
  if s:byte(last) ~= 91 then return nil end
  return last + 1, "]" .. s:sub(first + 1, last - 1) .. "]"
end

local function closer(s, pos, token, template_comment, count_braces)
  if template_comment then return s:find(token, pos, true) end
  local braces = 0
  while pos <= #s do
    if braces == 0 and starts(s, pos, token) then return pos end
    local c = s:byte(pos)
    if c == 34 or c == 39 then
      local quote = c
      pos = pos + 1
      while pos <= #s and s:byte(pos) ~= quote do
        if s:byte(pos) == 92 then pos = pos + 1 end
        pos = pos + 1
      end
      if pos > #s then return nil end
      pos = pos + 1
    elseif c == 45 and s:byte(pos + 1) == 45 then
      local body, finish = long_bracket(s, pos + 2)
      if body then
        local stop = s:find(finish, body, true)
        if not stop then return nil end
        pos = stop + #finish
      else
        local stop = s:find("[\r\n]", pos + 2)
        if not stop then return nil end
        pos = stop + 1
      end
    elseif c == 91 then
      local body, finish = long_bracket(s, pos)
      if body then
        local stop = s:find(finish, body, true)
        if not stop then return nil end
        pos = stop + #finish
      else pos = pos + 1 end
    else
      if count_braces and c == 123 then braces = braces + 1 end
      if count_braces and c == 125 and braces > 0 then braces = braces - 1 end
      pos = pos + 1
    end
  end
end

local function lexer(s, node, fail)
  local pos, right_trim = 1, false
  while pos <= #s do
    local open = s:find("{", pos, true)
    local mode, take, close
    while open do
      if starts(s, open, "{{{") then mode, take, close = "raw", 3, "}}}"; break end
      if starts(s, open, "{{") then mode, take, close = "expr", 2, "}}"; break end
      if starts(s, open, "{%") then mode, take, close = "code", 2, "%}"; break end
      if starts(s, open, "{#") then mode, take, close = "comment", 2, "#}"; break end
      open = s:find("{", open + 1, true)
    end
    local first, last = pos, (open or (#s + 1)) - 1
    local left_trim = open and s:byte(open + take) == 45
    if right_trim then while first <= last and is_space(s:byte(first)) do first = first + 1 end end
    if left_trim then while last >= first and is_space(s:byte(last)) do last = last - 1 end end
    if first <= last then node("text", first, first, s:sub(first, last)) end
    if not open then return end
    first = open + take + (left_trim and 1 or 0)
    local stop = closer(s, first, close, mode == "comment", mode == "expr" or mode == "raw")
    if not stop then fail(open, "QMR_UNCLOSED", "unclosed template delimiter") end
    right_trim = stop > first and s:byte(stop - 1) == 45
    first, last = trim_span(s, first, stop - (right_trim and 2 or 1))
    if mode ~= "comment" and first > last then fail(open, "QMR_EMPTY", "empty tag") end
    node(mode, open, first, s:sub(first, last))
    pos = stop + #close
  end
end

local function locate(s)
  local lines = {1}
  local i = 1
  while i <= #s do
    local stop = s:find("[\r\n]", i)
    if not stop then break end
    local following = s:byte(stop + 1)
    if (s:byte(stop) == 13 and following == 10) or (s:byte(stop) == 10 and following == 13) then
      stop = stop + 1
    end
    lines[#lines + 1] = stop + 1
    i = stop + 1
  end
  return function(offset)
    local low, high = 1, #lines
    while low < high do
      local center = (low + high + 1) // 2
      if lines[center] <= offset then low = center else high = center - 1 end
    end
    return low, offset - lines[low] + 1
  end
end

local function lua_string(text)
  local result = text:gsub('["\\%z\1-\31\127-\255]', function(c)
    if c == '"' then return '\\"' end
    if c == "\\" then return "\\\\" end
    if c == "\n" then return "\\n" end
    if c == "\r" then return "\\r" end
    if c == "\t" then return "\\t" end
    return string.format("\\%03d", c:byte())
  end)
  return '"' .. result .. '"'
end

-- Renderer support is generated into the Mune chunk. It never loads a host
-- module, reads a file, or evaluates an include outside the compiled bundle.
local renderer = [==[
local data = data or {}
local __q_templates = {}
local __q_parts = {}
local __q_count = 0
local __q_active = {}
local __q_depth = 0
local __q_safe = {}
local __q_html = {["&"]="&amp;",["<"]="&lt;",[">"]="&gt;",['"']="&quot;",["'"]="&#39;"}
local __q_hex = "0123456789ABCDEF"
local function __q_hexbyte(n)
  local a = n // 16 + 1
  local b = n % 16 + 1
  return string.sub(__q_hex,a,a) .. string.sub(__q_hex,b,b)
end
local function __q_write(text, site)
  if #text > __q_limit - __q_count then error((site or "") .. "QMR_OUTPUT: output exceeds configured limit") end
  __q_count = __q_count + #text
  __q_parts[#__q_parts + 1] = text
end
local function __q_escape(text, codec)
  local parts = {}
  if codec == "json" then parts[1] = '"' end
  for i = 1, #text do
    local c = string.sub(text,i,i)
    local n = string.byte(text,i)
    if codec == "json" then
      if c == '"' or c == "\\" then c = "\\" .. c
      elseif n < 32 then c = "\\u00" .. __q_hexbyte(n) end
    elseif codec == "html" or codec == "xml" then
      if c == "'" and codec == "xml" then c = "&apos;"
      else c = __q_html[c] or c end
    end
    parts[#parts + 1] = c
  end
  if codec == "json" then parts[#parts + 1] = '"' end
  return table.concat(parts)
end
local function __q_text(value, site)
  local kind = type(value)
  if kind == "table" and __q_safe[value] ~= nil then return __q_safe[value] end
  if kind == "nil" then return "" end
  if kind == "string" or kind == "number" or kind == "boolean" then return tostring(value) end
  error((site or "") .. "QMR_VALUE: interpolation requires a scalar")
end
local function __q_emit(value, escape, site)
  local text = __q_text(value,site)
  if escape then
    local codec = __q_codec
    local kind = type(value)
    if codec == "json" and kind == "nil" then text = "null"
    elseif codec == "json" and kind ~= "number" and kind ~= "boolean" then text = __q_escape(text,codec)
    elseif codec == "xml" then text = __q_escape(text,codec)
    elseif codec == "html" and (kind ~= "table" or __q_safe[value] == nil) then text = __q_escape(text,codec) end
  end
  __q_write(text,site)
end
local qmr = {}
function qmr.default(value, fallback)
  if value == nil then return fallback end
  return value
end
function qmr.escape_html(value)
  return __q_escape(__q_text(value),"html")
end
function qmr.escape_url(value)
  local parts = {}
  local text = __q_text(value)
  for i = 1, #text do
    local n = string.byte(text,i)
    if n >= 65 and n <= 90 or n >= 97 and n <= 122 or n >= 48 and n <= 57 or
       n == 45 or n == 46 or n == 95 or n == 126 then
      parts[#parts + 1] = string.sub(text,i,i)
    else
      parts[#parts + 1] = "%" .. __q_hexbyte(n)
    end
  end
  return table.concat(parts)
end
function qmr.safe_html(value)
  local tagged = {}
  __q_safe[tagged] = __q_text(value)
  return tagged
end
local function __q_invoke(key, vars, site)
  site = site or ""
  local fn = __q_templates[key]
  if not fn then error(site .. "QMR_INCLUDE: unknown template " .. key) end
  if vars ~= nil and type(vars) ~= "table" then error(site .. "QMR_INCLUDE: vars must be a table") end
  if __q_active[key] then error(site .. "QMR_INCLUDE_CYCLE: " .. key) end
  if __q_depth >= 32 then error(site .. "QMR_INCLUDE_DEPTH: include nesting exceeds 32") end
  __q_active[key] = true
  __q_depth = __q_depth + 1
  fn(vars or {})
  __q_depth = __q_depth - 1
  __q_active[key] = nil
end
local function __q_include(parent, site, path, vars)
  if type(path) ~= "string" or #path > 4096 or #path == 0 or string.sub(path,1,1) == "/" then
    error(site .. "QMR_INCLUDE: expected a relative template path")
  end
  local parts = {}
  local begin = 1
  for i = 1, #path + 1 do
    local n
    if i <= #path then n = string.byte(path,i) end
    if n == 92 or n ~= nil and n < 32 then error(site .. "QMR_INCLUDE: invalid path") end
    if n == 47 or n == nil then
      local part = string.sub(path,begin,i - 1)
      if part == ".." then error(site .. "QMR_INCLUDE: parent traversal is forbidden") end
      if part ~= "." and part ~= "" then parts[#parts + 1] = part end
      begin = i + 1
    end
  end
  if #parts == 0 then error(site .. "QMR_INCLUDE: expected a template filename") end
  __q_invoke(parent .. table.concat(parts,"/"),vars,site)
end
]==]

local function compile(bundle)
  local codec, max_output, main, files, order = unpack_bundle(bundle)
  local chunks, maps = {}, {}
  local bytes, map_bytes, lua_line, nodes = 0, 0, 1, 0
  local function add(segment, key, line, col)
    assert(bytes + #segment <= MAX_COMPILED, "QMR_COMPILED_SIZE: generated Lua source exceeds limit")
    chunks[#chunks + 1] = segment
    bytes = bytes + #segment
    if key then
      local record = tostring(lua_line) .. "\t" .. key .. "\t" .. tostring(line) .. "\t" .. tostring(col) .. "\n"
      assert(map_bytes + #record <= MAX_MAP, "QMR_COMPILED_SIZE: source map exceeds limit")
      maps[#maps + 1] = record
      map_bytes = map_bytes + #record
    end
    local _, n = segment:gsub("\n", "")
    lua_line = lua_line + n
  end
  add("local __q_codec = " .. lua_string(codec) .. "\n")
  add("local __q_limit = " .. tostring(max_output) .. "\n")
  add(renderer)
  for _, key in ipairs(order) do
    local s = files[key]
    local location = locate(s)
    local function fail(offset, code, message)
      local line, col = location(offset)
      error(key .. ":" .. tostring(line) .. ":" .. tostring(col) .. ": " .. code .. ": " .. message, 0)
    end
    local parent = key:match("^(.*[/])") or ""
    add("__q_templates[" .. lua_string(key) .. "] = function(vars)\n", key, 1, 1)
    local function emit(offset, first, prefix, body, suffix, trailing_line)
      -- Preserve one map row per generated line. CR/LF pairs count as one;
      -- bare CR in Lua bodies is normalized like Lua's own lexer.
      local from = 1
      while true do
        local at = body:find("[\r\n]", from)
        local line, col = location((from == 1) and offset or first + from - 1)
        if not at then
          local current = (from == 1 and prefix or "") .. body:sub(from)
          if trailing_line then
            add(current .. "\n", key, line, col)
            add(suffix .. "\n", key, line, col)
          else add(current .. suffix .. "\n", key, line, col) end
          break
        end
        add((from == 1 and prefix or "") .. body:sub(from, at - 1) .. "\n", key, line, col)
        local a, b = body:byte(at), body:byte(at + 1)
        if (a == 10 and b == 13) or (a == 13 and b == 10) then at = at + 1 end
        from = at + 1
      end
    end
    lexer(s, function(mode, open, first, body)
      nodes = nodes + 1
      if nodes > MAX_NODES then fail(open, "QMR_NODES", "too many template nodes") end
      local origin_line, origin_col = location(open)
      local site = lua_string(key .. ":" .. tostring(origin_line) .. ":" .. tostring(origin_col) .. ": ")
      if mode == "text" then
        emit(open, first, "__q_write(", lua_string(body), "," .. site .. ")")
      elseif mode == "expr" or mode == "raw" then
        emit(open, first, "__q_emit((", body, (mode == "expr" and "),true," or "),false,") .. site .. ")", true)
      elseif mode == "code" then
        if body == "include" or starts(body, 1, "include") and is_space(body:byte(8)) then
          local start = first + 7
          while start < first + #body and is_space(s:byte(start)) do start = start + 1 end
          if start == first + #body then fail(open, "QMR_INCLUDE", "include requires a path expression") end
          emit(open, start, "__q_include(" .. lua_string(parent) .. "," .. site .. ",",
            s:sub(start,first + #body - 1), ")", true)
        else emit(open, first, "", body, "") end
      end
    end, fail)
    local line, col = location(#s + 1)
    add("end\n", key, line, col)
  end
  add("__q_invoke(" .. lua_string(main) .. ",nil)\n")
  add("return table.concat(__q_parts)\n")
  return "QMRP1\n" .. tostring(bytes) .. "\n" .. table.concat(chunks) .. "\n" .. table.concat(maps)
end

return {
  forms = {CompileBundle = true},
  options = {CompileBundle = {from = "string", bytes = "string", version = "number", strict = "boolean"}},
  lower = function(f)
    local from, bytes = f.a.from, f.a.bytes
    assert(f.a.version == 1 and f.a.strict == true and from and bytes,
      "QMR requires strict version 1 and input/length bindings")
    assert(#f.kids == 0 and f.raw == "", "CompileBundle does not take a body")
    return function(env)
      local bundle = env[from]
      assert(type(bundle) == "string" and env[bytes] == #bundle, "QMR_BUNDLE: source length mismatch")
      return compile(bundle)
    end
  end
}
