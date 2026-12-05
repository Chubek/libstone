-- POSIX lexical operations only: no filesystem, symlink, or permission checks.
local function normalize(path)
  local rooted = path:sub(1, 1) == "/"
  local parts = {}
  for part in path:gmatch("[^/]+") do
    if part == ".." then
      if #parts > 0 and parts[#parts] ~= ".." then
        parts[#parts] = nil
      elseif not rooted then
        parts[#parts + 1] = ".."
      end
    elseif part ~= "." then
      parts[#parts + 1] = part
    end
  end
  local joined = table.concat(parts, "/")
  if rooted then return "/" .. joined end
  return joined == "" and "." or joined
end

local function trimmed(path)
  local bare = path:gsub("/+$", "")
  if bare ~= "" then return bare end
  return path == "" and "." or "/"
end

local function basename(path)
  local bare = trimmed(path)
  return bare:match("([^/]+)$") or "/"
end

local function dirname(path)
  local bare = trimmed(path)
  if bare == "/" then return "/" end
  local parent = bare:match("^(.*)/[^/]+$")
  if not parent then return "." end
  parent = parent:gsub("/+$", "")
  return parent == "" and "/" or parent
end

local function valid(path, head)
  assert(type(path) == "string", head .. " requires a String input")
  assert(not path:find(string.char(0), 1, true), head .. " disallows NUL in paths")
  return path
end

local ops = {
  Normalize = normalize, Basename = basename, Dirname = dirname,
  IsAbsolute = function(path) return path:sub(1, 1) == "/" end,
  Join = function(path, base)
    if base == "" or path:sub(1, 1) == "/" then return normalize(path) end
    return normalize(base .. "/" .. path)
  end,
  Extension = function(path)
    local name = basename(path)
    local stem, ext = name:match("^(.*)(%.[^.]*)$")
    if not stem or stem == "" or name == ".." or ext == "." then return "" end
    return ext
  end,
}

local forms, options = {}, {}
for name in pairs(ops) do
  forms[name] = true
  options[name] = {from = "string"}
end
options.Join.base = "string"

return {
  forms = forms, options = options, children = true,
  lower = function(f)
    local op, base = ops[f.op], f.a.base
    if f.op == "Join" then
      assert(base ~= nil, f.head .. " requires base")
      valid(base, f.head)
    end
    local from, child, raw = f.a.from, f.kids[1], f.raw
    assert(#f.kids <= 1 and not (from and child), f.head .. " takes one input")
    assert(not (from or child) or raw == "", f.head .. " takes one input")
    assert(not child or child.evaluate, f.head .. " requires an expression child")
    assert(not from or from:match("^[%a_][%w_]*$"), f.head .. " from must name a binding")
    if not from and not child then
      local value = op(valid(raw, f.head), base)
      return function() return value end
    end
    return function(env)
      local value
      if child then value = child.evaluate(env) else value = env[from] end
      return op(valid(value, f.head), base)
    end
  end,
}
