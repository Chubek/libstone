-- Native helpers are dynamically scoped to the current YANTLR service call.
ly1.define("Services[Demo]::Run", 1, function(source)
  local parsed = ly1.parse("start <- [0-9]+;", source)
  if not parsed.matched then error("invalid number") end
  local image = ly1.call("Services[Compiler]::Compile", {
    name = "demo", expr = {"add", tonumber(source), 2}
  })
  ly1.call("Services[IO]::Emit", "lua-generated.c", image.c11)
  local providers = ly1.describe()
  return {matched = parsed.matched, providers = #providers, folded = image.folded}
end)
