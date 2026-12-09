local tags = {Document="#document", Text="#text", Paragraph="p", Strong="strong",
              Emphasis="em", InlineCode="code", CodeBlock="pre", Link="a",
              List="ul", ListItem="li", Heading=true}
local function attach(parent, item)
  if type(item) == "table" then
    for _, child in ipairs(item) do attach(parent,child) end
  elseif type(item) == "string" then
    markup_attach(parent,markup_node("#text",item))
  elseif item ~= nil then
    markup_attach(parent,item)
  end
end
local function construct(f, env)
  local tag = assert(tags[f.op], f.head)
  if f.op == "Heading" then
    local binding = tostring(f.a.level):match("^Length%(([%w_]+)%)$")
    local level = binding and #assert(env[binding],binding) or f.a.level
    assert(type(level) == "number" and level>=1 and level<=6,"invalid heading level")
    tag = "h"..level
  elseif f.op == "List" and f.a.ordered then tag="ol" end
  local value
  if f.raw ~= "" then
    local key = f.raw:match("^%s*([%w_]+)%s*;?%s*$")
    value = assert(env[key],"unbound action value "..f.raw)
  end
  local node = markup_node(tag,f.op=="Text" and value or "")
  if f.op == "Link" then markup_attr(node,"href",assert(env[f.a.href],"unbound href")) end
  if f.op == "CodeBlock" then
    local code=markup_node("code","")
    markup_attach(node,code)
    if f.a.language and env[f.a.language] ~= "" then markup_attr(code,"class","language-"..env[f.a.language]) end
    attach(code,value)
  elseif f.op ~= "Text" then attach(node,value) end
  for _,child in ipairs(f.kids) do
    assert(child.module == f.module,"expected markup constructor")
    attach(node,construct(child,env))
  end
  return node
end
return {forms=tags, construct=construct,
  options={Heading={level="expression"},Link={href="string"},List={ordered="boolean"},
           CodeBlock={language="string"}}}
