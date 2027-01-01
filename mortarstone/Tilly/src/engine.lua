-- Tilly engine (rewritten against the Tilly SDK).
--
-- Tilly is not an expression language.  A source file is a declaration plus a
-- sequence of calls into the bundled library.  This engine owns no semantics:
-- it resolves each `Ns:Op` against the SDK directive registry, decodes named
-- arguments through the imported symbol packs, and hands resolved forms to the
-- library's own handlers (`lower`, `plan`, `declare`, `website`).
--
-- The SDK supplies the form forest, the module catalogue and alias table, the
-- directive registry, diagnostics, and the output sink.  The host runtime
-- supplies the Lua modules that implement the libraries.

local checking = mode == "check"
local inspecting = mode == "inspect"
local daemonizing = mode == "daemon"

local function trim(s) return (s:gsub("^%s+", ""):gsub("%s+$", "")) end

local function fail(code, message, offset)
  tilly_diag(code, message, offset or 0)
  error(message, 0)
end

-- 1. Form forest -----------------------------------------------------------
-- The frontend owns the parsed forms; this engine only borrows indices.
local function read_form(index)
  local form = {
    head = tilly_form_head(index),
    args = tilly_form_args(index),
    raw = tilly_form_raw(index),
    offset = tilly_form_offset(index),
    kids = {},
  }
  for i = 0, tilly_form_child_count(index) - 1 do
    form.kids[#form.kids + 1] = read_form(tilly_form_child(index, i))
  end
  return form
end

local forms = {}
for i = 0, tilly_form_count() - 1 do
  local form = read_form(tilly_form_root(i))
  if form.head ~= "%meta" then forms[#forms + 1] = form end
end

-- 2. Prelude and alias bindings ------------------------------------------
local aliases = {}
local packs = {}
local meta = {}
local meta_ops = tilly_meta_names()
for op in meta_ops:gmatch("[^,]+") do meta[op] = true end
local defaults = {
  Proc = "std.imperative.proc",
  Env = "std.system.env",
  Type = "std.types.core",
  Expr = "std.expr.arithmetic",
  SExpr = "std.data.sexpr",
}

local function register_module(name, module)
  local ops = {}
  for op in pairs(module.forms or {}) do ops[#ops + 1] = op end
  if #ops > 0 then tilly_directive_register_ops(name, table.concat(ops, ",")) end
end

local function bind_alias(name, path)
  assert(name ~= "Meta", "Meta is a reserved directive namespace")
  local module = modules[path]
  if not module then fail("tilly.engine.module", "unknown module " .. tostring(path)) end
  aliases[name] = module
  register_module(name, module)
  return module
end

bind_alias("G", "std.system.core")
tilly_directive_register_ops("G", "Declare,Import,ImportKernel,Symbol,SymbolPack")
for name in tostring(preludes or ""):gmatch("[^,]+") do
  if defaults[name] then
    local path = tilly_resolve(name)
    if path == "" then path = defaults[name] end
    assert(tilly_import(name, path), "unknown module " .. path)
    bind_alias(name, path)
  else
    local pack = assert(modules["symbols.literals." .. name], "unknown prelude " .. name)
    packs[#packs + 1] = pack
  end
end

local procedures, reverse, statements = {}, {}, {}
local site

-- 3. Argument decoding ----------------------------------------------------
local function decode(s)
  if modules["std.system.env"].registers[s] then return s end
  for _, pack in ipairs(packs) do
    local value = pack.decode(s)
    if value ~= nil then return value end
  end
  assert(s:match("^[%a_][%w_.]*$") or s:match("^Length%([%w_]+%)$"),
         "unrecognized argument " .. s)
  return s
end

local function arguments(s)
  local out = {}
  for _, part in ipairs(modules["std.types.core"].split(s)) do
    local key, value = part:match("^%s*([%a_][%w_]*)%s*:%s*(.-)%s*$")
    assert(key and value ~= "" and out[key] == nil,
           "invalid or duplicate named argument " .. part)
    if value:match("^[%w_]+:") or (key == "type" and value:find("(", 1, true)) then
      out[key] = value
    else
      out[key] = decode(value)
    end
  end
  return out
end

-- The host namespace is installed only by the typed embedding SDK. It uses
-- actual Tilly forms, nested evaluation and the same lexical environments.
if embedded then
  local host = { embedded = true, children = true,
    forms = { Call=true, Signature=true, List=true, Value=true, Nil=true,
              Array=true, Map=true, Entry=true, Real=true },
    options = { Call={name="string"}, Signature={name="string"}, Entry={key="string"} } }
  local function value(f, env)
    local raw = trim(f.raw)
    local v = env[raw]
    if v == nil then v = decode(raw) end
    return v
  end
  function host.lower(f)
    local op = f.op
    if op == "Call" or op == "Signature" then
      assert(f.a.name and f.a.name ~= "", "Host:" .. op .. " requires name")
      assert(trim(f.raw) == "", "Host:" .. op .. " expects nested forms")
      if op == "Signature" then
        assert(#f.kids == 0, "Host:Signature takes no arguments")
        return function() return tilly_embed_call("signature", f.a.name) end
      end
      return function(env)
        local values = {}
        for i, child in ipairs(f.kids) do values[i] = child.evaluate(env) end
        return tilly_embed_call("call", f.a.name, table.unpack(values, 1, #f.kids))
      end
    elseif op == "List" or op == "Nil" then
      assert(#f.kids == 0 and trim(f.raw) == "", "Host:" .. op .. " takes no body")
      if op == "Nil" then return function() return nil end end
      return function() return tilly_embed_call("list") end
    elseif op == "Value" or op == "Real" then
      assert(#f.kids == 0 and trim(f.raw) ~= "", "Host:" .. op .. " requires a raw value")
      if op == "Real" then
        return function() return assert(tonumber(trim(f.raw)), "invalid real") + 0.0 end
      end
      return function(env) return value(f, env) end
    elseif op == "Array" then
      assert(trim(f.raw) == "", "Host:Array expects nested values")
      return function(env)
        local a = {}
        for i, child in ipairs(f.kids) do
          local v = child.evaluate(env)
          assert(v ~= nil, "nil collection element is not representable in Tilly")
          a[i] = v
        end
        return a
      end
    elseif op == "Entry" then
      assert(f.a.key and #f.kids == 1 and trim(f.raw) == "", "Host:Entry requires key and one value")
      return function(env) return f.kids[1].evaluate(env) end
    elseif op == "Map" then
      assert(trim(f.raw) == "", "Host:Map expects nested entries")
      for _, child in ipairs(f.kids) do assert(child.module == host and child.op == "Entry", "Host:Map expects Host:Entry") end
      return function(env)
        local m = {}
        for _, child in ipairs(f.kids) do
          local key, v = child.a.key, child.evaluate(env)
          assert(m[key] == nil and v ~= nil, "duplicate key or nil map value")
          m[key] = v
        end
        return m
      end
    end
    error("unknown embedded operation")
  end
  aliases.Host = host
end

-- Kernel literals preserve integers, reals and strings. Native handles and
-- record values are evaluated as nested forms, never decoded from addresses.
local function kernel_value(raw, env)
  local key = trim(raw)
  local v = env[key]
  if v ~= nil then return v end
  local number = tonumber(key)
  if number ~= nil then return number end
  return decode(key)
end
local function kernel_arguments(f, env)
  local values = {}
  if #f.kids > 0 then
    for i, child in ipairs(f.kids) do values[i] = child.evaluate(env) end
  else
    for i, raw in ipairs(modules["std.types.core"].split(trim(f.raw))) do
      values[i] = kernel_value(raw, env)
    end
  end
  return values
end
if have_kerncc then
  local k = {kernel=true, children=true,
    forms={Alloc=true, Buffer=true, Read=true, Write=true, Field=true,
           Address=true, Deref=true, Size=true,
           Record=true, Entry=true, Array=true, Value=true},
    options={Entry={key="string"}}}
  function k.lower(f)
    local op=f.op
    assert(#f.kids==0 or trim(f.raw)=="", "mixed kernel value arguments")
    if op=="Record" then
      assert(trim(f.raw)=="", "Kern:Record expects entries")
      for _, child in ipairs(f.kids) do
        assert(child.module==k and child.op=="Entry", "Kern:Record expects Kern:Entry")
      end
      return function(env)
        local m={}
        for _, child in ipairs(f.kids) do
          local key,value=child.a.key,child.evaluate(env)
          assert(m[key]==nil and value~=nil,"duplicate or nil kernel record member")
          m[key]=value
        end
        return m
      end
    elseif op=="Entry" then
      assert(f.a.key and #f.kids<=1,"Kern:Entry requires key and one value")
    end
    local expected=({Alloc=1, Buffer=1, Read=2, Write=2, Field=2, Address=1, Deref=1, Size=1, Entry=1, Value=1})[op]
    local n=#f.kids>0 and #f.kids or #modules["std.types.core"].split(trim(f.raw))
    assert(op=="Array" or expected==n,"kernel value argument count mismatch on "..f.head)
    return function(env)
      local values=kernel_arguments(f,env)
      if op=="Entry" or op=="Value" then return values[1] end
      if op=="Array" then return values end
      return tilly_kerncc_value(op,table.unpack(values,1,n))
    end
  end
  aliases.Kern=k
end

local function resolve(form)
  local ns, op = form.head:match("^([%w_]+):([%w_]+)$")
  if ns == "Meta" then
    assert(meta[op] and tilly_directive_present(ns, op),
           "unknown meta variable " .. form.head .. " at byte " .. form.offset)
    assert(#form.kids == 0 and form.raw == "", form.head .. " takes no body")
    local args = arguments(form.args)
    local option
    for name, value in pairs(args) do
      if op == "Env" and name == "name" then
        assert(type(value) == "string" and value ~= "", "Meta:Env expects a nonempty name")
      elseif op == "ARGV" and name == "index" then
        assert(type(value) == "number" and value >= 1 and value % 1 == 0,
               "Meta:ARGV expects a positive integer index")
      else
        error("unknown argument " .. name .. " on " .. form.head)
      end
      option = value
    end
    form.module, form.op, form.a = meta, op, args
    form.evaluate = function() return tilly_meta_value(op, option) end
    return
  end
  assert(aliases[ns], "unimported namespace " .. tostring(ns) .. " at byte " .. form.offset)
  local module = aliases[ns]
  -- Kernel operations are execution-local; never leave their names in the
  -- reusable SDK directive registry.
  local present
  if module.kernel or module.embedded then present = module.forms[op]
  else present = tilly_directive_present(ns, op) end
  assert(present, "unknown form " .. form.head .. " at byte " .. form.offset)
  form.module = module
  form.op = op
  local call = form.module == modules["std.imperative.proc"] and op == "Call"
  local types = modules["std.types.core"]
  local istype = form.module == types
  local member = form.op == "AddField" or form.op == "AddVariant"
  if istype then
    if member or op == "New" or op == "NewEnv" then
      form.a = arguments(form.args)
    else
      form.a = {}
    end
    for _, child in ipairs(form.kids) do
      if op == "New" and form.a.kind == "alias" then
        assert(child.head:match("^([%w_]+):") == ns and #child.kids == 0,
               "expected aliased type")
      else
        resolve(child)
        assert(child.member, "expected a type member")
      end
    end
    if member then
      form.member = true
    else
      form.evaluate = types.declare(form, ns)
    end
    return
  end
  form.a = call and {} or arguments(form.args)
  if form.module == modules["std.system.env"] and form.a.type then
    local qualifier = form.a.type:match("^([%w_]+):")
    if qualifier then
      assert(aliases[qualifier] == types, "unimported type namespace " .. qualifier)
    end
    form.type_ns = qualifier or "Type"
  end
  form.decode = decode
  for _, child in ipairs(form.kids) do resolve(child) end
  local allowed = (form.module.options or {})[op] or {}
  for key, value in pairs(form.a) do
    local expected = assert(allowed[key],
                            "unknown argument " .. key .. " on " .. form.head ..
                            " at byte " .. form.offset)
    assert(expected == "expression" or type(value) == expected,
           "invalid " .. key .. " on " .. form.head)
  end
  if form.module.bodies and form.module.bodies[op] then
    assert(form.raw == "", "expected nested forms in " .. form.head)
  end
  if call then
    local name = trim(form.args)
    form.evaluate = function(env)
      local procedure = assert(procedures[name], "unknown procedure " .. name)
      local values = {}
      for _, child in ipairs(form.kids) do values[#values + 1] = child.evaluate(env) end
      if #form.kids == 0 and trim(form.raw) ~= "" then
        for word in form.raw:gmatch("[^,]+") do
          local key = trim(word)
          local value = env[key]
          if value == nil then value = decode(key) end
          values[#values + 1] = value
        end
      end
      assert(#values == #procedure.parameters, "procedure argument count mismatch")
      return procedure.call(values[1], env, values)
    end
  elseif form.module.lower then
    assert(form.module.children or #form.kids == 0, "expected raw payload in " .. form.head)
    form.system_core = aliases.G
    form.prelude_expr = modules["std.expr.arithmetic"]
    form.evaluate = form.module.lower(form)
  elseif not (form.module.raw and form.module.raw[op]) and op ~= "Literal" and
         op ~= "Regex" and op ~= "Until" then
    form.raw = trim(form.raw):gsub(";%s*$", "")
  end
end

-- 4. File declaration and interfaces --------------------------------------
local declaration = table.remove(forms, 1)
assert(declaration and declaration.head == "G:Declare",
       "first expression must be G:Declare")
local header = trim(declaration.args)
local kind, alias = header:match("^([%a]+)%s+as%s+([%a_][%w_]*)$")
kind = kind or header:match("^([%a]+)")

local function identifier(s)
  assert(type(s) == "string" and s:match("^[%a_][%w_]*$"), "invalid identifier " .. tostring(s))
  return s
end

local function qualified(s)
  assert(s ~= "" and not s:match("^%.") and not s:match("%.$") and not s:find("..", 1, true),
         "invalid qualified name " .. s)
  for part in s:gmatch("[^.]+") do identifier(part) end
  return s
end

local exports = {}
local function export(name, what)
  assert(not exports[name], "duplicate interface declaration " .. name)
  exports[name] = what
end

local function interface(form, parent, prefix)
  local ns, op = form.head:match("^([%w_]+):([%w_]+)$")
  assert(ns == alias and trim(form.raw) == "", "invalid interface form " .. form.head)
  local name, role
  if not parent and op == "DeclareEnv" then
    name = arguments(form.args).name
    role = "environment"
  elseif not parent and op == "DeclarePackage" then
    local root, dir = form.args:match("^%s*root%s*:%s*([%w_]+)%s*,%s*dir%s*:%s*(.-)%s*$")
    assert(root and dir ~= "", "expected package root and directory")
    name = root
    role = "package " .. dir
  elseif parent == "DeclarePackage" and (op == "DeclarePackage" or op == "DeclareModule") then
    name = trim(form.args)
    role = op == "DeclareModule" and "module" or "package"
  elseif parent == "DeclareEnv" and (op == "AddSymbol" or op == "AddType") then
    name = trim(form.args)
    role = op == "AddType" and "type" or "symbol"
  else
    error("invalid interface nesting for " .. form.head)
  end
  local path = prefix .. "." .. identifier(name)
  export(path, role)
  for _, child in ipairs(form.kids) do interface(child, op, path) end
end

if kind == "Interface" or kind == "Module" then
  assert(alias or header == kind, "malformed file declaration")
  assert(#declaration.kids == 0, "expected qualified file name")
  local name = qualified(trim(declaration.raw))
  if kind == "Interface" then
    alias = alias or "Intf"
    for _, form in ipairs(forms) do interface(form, nil, name) end
    forms = {}
  else
    assert(not alias, "Module takes a qualified name")
  end
  if inspecting then
    local lines = {}
    for path, role in pairs(exports) do lines[#lines + 1] = role .. " " .. path end
    table.sort(lines)
    table.insert(lines, 1, kind .. " " .. name)
    if kind == "Interface" then return table.concat(lines, "\n") .. "\n" end
  end
  assert(checking or inspecting, "only Program files can run")
else
  assert(kind == "Program", "unknown file kind " .. tostring(kind))
  assert(manifest_json ~= "", "Program requires a YAML manifest")
  local options = arguments(assert(header:match("^Program%s*,%s*(.+)$"),
                                   "expected Program type and specs"))
  assert(options.type == "CLI" and options.specs == "YAML", "expected type: CLI, specs: YAML")
  for key in pairs(options) do
    assert(key == "type" or key == "specs", "unknown Program option " .. key)
  end
end

-- 5. Import and symbol declarations --------------------------------------
-- The host returns one `symbol:arity,` entry per exported C function. Parse
-- it strictly instead of letting a malformed list silently truncate exports.
local function kernel_exports(name, fspec)
  assert(type(fspec) == "string" and fspec ~= "", "empty kernel export list for " .. name)
  local exports, arity = {}, {}
  local pos = 1
  while pos <= #fspec do
    local symbol, count, consumed = fspec:sub(pos):match("^([%a_][%w_]*):(%d+),()")
    assert(symbol, "malformed kernel export list for " .. name)
    local value = tonumber(count)
    assert(value and value >= 0 and value <= 8,
           "kernel arity out of range for " .. name .. ": " .. symbol)
    assert(not exports[symbol], "duplicate kernel export for " .. name .. ": " .. symbol)
    exports[symbol], arity[symbol] = true, value
    pos = pos + consumed - 1
  end
  return exports, arity
end

for _, form in ipairs(forms) do
  assert(form.head ~= "G:Declare", "duplicate G:Declare")
  if form.head == "G:ImportKernel" then
    assert(kind == "Program", "G:ImportKernel requires a Program file")
    assert(have_kerncc, "this Tilly build has no KernCC backend")
    local name = identifier(trim(form.args))
    local path = trim(form.raw)
    assert(path:match("^kernels%.millstone%.[%w_+%.%-]+$") ~= nil,
           "KernCC import path must start with kernels.millstone.")
    assert(#form.kids == 0 and not aliases[name] and name ~= "Meta" and name ~= "G",
           "invalid or duplicate kernel import " .. name)
    local fspec = tilly_kerncc_import(name, path)
    local exports, arity = kernel_exports(name, fspec)
    local module = {
      forms = exports,
      kernel = true,
      children = true,
      lower = function(f)
        assert(#f.kids == 0 or trim(f.raw) == "", "mixed kernel arguments on " .. f.head)
        local words = modules["std.types.core"].split(trim(f.raw))
        local supplied = #f.kids > 0 and #f.kids or #words
        assert(supplied == arity[f.op],
               "kernel argument count mismatch on " .. f.head .. ": expected " ..
               tostring(arity[f.op]) .. ", got " .. tostring(supplied))
        return function(env)
          local values = kernel_arguments(f, env)
          return tilly_kerncc_call(name, f.op, table.unpack(values, 1, arity[f.op]))
        end
      end,
    }
    aliases[name] = module
  elseif form.head == "G:Import" then
    _, renamed = trim(form.args):match("^([%a_][%w_]*)%s+as%s+([%a_][%w_]*)$")
    local path = trim(form.raw)
    assert(path ~= "", "import requires a module path")
    local name = renamed or trim(form.args)
    if name == "" then name = path:match("([^.]+)$") end
    assert(name and name:match("^[%a_][%w_]*$") and name ~= "G" and
           (not aliases[name] or aliases[name] == modules[path]),
           "invalid or duplicate import " .. tostring(name))
    assert(tilly_import(name, path), "unknown module " .. path)
    bind_alias(name, path)
    reverse[path] = name
  elseif form.head == "G:Symbol" then
    local spec = arguments(form.args)
    local pattern = "^" .. assert(spec.pattern, "symbol pattern required") .. "$"
    assert(spec.name, "symbol name required")
    string.match("", pattern)
    packs[#packs + 1] = {
      decode = function(value)
        if value:match(pattern) then return value end
      end,
    }
  elseif form.head == "G:SymbolPack" then
    assert(form.args:match("^%s*scope%s*:%s*global%s*$"), "expected global symbol pack")
    local module = assert(modules[trim(form.raw)], "unknown symbol pack " .. form.raw)
    assert(module.decode, "expected a symbol pack")
    packs[#packs + 1] = module
  else
    resolve(form)
    assert(not form.member, "type member requires enclosing declaration")
    if form.evaluate then
      modules["std.imperative.closure"].check(form, {})
      if not form.typevalue then statements[#statements + 1] = form.evaluate end
    elseif form.module.website then
      assert(not site, "one HTTP website per program")
      site = form
    else
      assert(form.module.plan and form.op == "Define", "expected a procedure definition (" .. form.head .. " op=" .. tostring(form.op) .. " plan=" .. tostring(form.module.plan) .. ")")
      local name = assert(form.a.name, "procedure name required")
      assert(not procedures[name], "duplicate procedure " .. name)
      procedures[name] = form.module.plan(form, modules["std.parsers.peg"],
                                          modules["std.io.file"],
                                          reverse["std.ir.markup"])
    end
  end
end
modules["std.types.core"].finish()

-- 6. Run ------------------------------------------------------------------
local web
assert(not embedded or not site, "embedded Tilly cannot open an HTTP listener")
if site then web = site.module.website(site, procedures) end
if inspecting then
  return (kind == "Program" and manifest_json or kind .. " " .. trim(declaration.raw)) .. "\n"
end
if checking then
  if web then web(true, {}) end
  return "OK\n"
end

assert(not daemonizing or web, "daemon requires an HTTP Serve form")
assert(not proc or not web, "a website runs without a CLI procedure argument")
local outputs = {}
local function append(value)
  if value ~= nil then outputs[#outputs + 1] = tostring(value) end
end

local procedure
local closure = modules["std.imperative.closure"]
if proc then
  procedure = assert(procedures[proc], "unknown procedure " .. proc)
  assert(procedure.resulttype ~= "Closure", "CLI procedure cannot return a Closure")
  for _, kind in ipairs(procedure.parameter_types) do
    assert(kind ~= "Closure", "CLI procedure cannot take a Closure argument")
  end
end
local globals = {}
tilly_meta_start()
local last
for _, statement in ipairs(statements) do
  local value = statement(globals)
  assert(not closure.is(value), "cannot export a Closure; call it from a procedure")
  last = value
  if not embedded and value ~= nil then tilly_print(tostring(value)) end
end
if embedded then
  tilly_embed_result(last)
  return ""
end
if web then web(false, globals) end
if procedure then
  if procedure.parameter then
    assert(#inputs > 0, "procedure requires at least one argument")
  else
    assert(#inputs == 0, "procedure takes no arguments")
    inputs = { false }
  end
  for _, input in ipairs(inputs) do
    local result = procedure.call(input, globals)
    if procedure.document then result = markup_html(result) end
    append(result)
  end
end
if #outputs == 0 then return "" end
return table.concat(outputs, "\n") .. "\n"
