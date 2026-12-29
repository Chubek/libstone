#pragma once
#include "../DSLGen/DSLGen.hpp"

namespace henpeck::plugins {
class CCLog {
    const CompiledLanguage& spec_;
    static std::string rule(std::string_view sort){
        if(sort=="Int")return "hp_int";
        if(sort=="Nat")return "hp_nat";
        if(sort=="Bool")return "hp_bool";
        return "hp_sort_"+std::string(sort);
    }
    static std::string ctor(std::string_view name){return "hp_ctor_"+std::string(name);}
    static std::string literal(std::string_view sort){
        if(sort=="Int")return "HPINT";
        if(sort=="Nat")return "HPNAT";
        if(sort=="Bool")return "HPBOOL";
        return rule(sort);
    }
    struct Shape { std::string type; std::vector<std::vector<std::string>> children; };
    static std::string lua_shapes(const std::map<std::string,Shape>& shapes){
        std::string out="local shapes = {\n";
        for(const auto& [name,shape]:shapes){
            out+=" ["+q(name)+"]={type="+q(shape.type)+",children={";
            for(const auto& choices:shape.children){
                out+="{";
                for(const auto& choice:choices)out+="["+q(choice)+"]=true,";
                out+="},";
            }
            out+="}},\n";
        }
        return out+"}\n";
    }
public:
    explicit CCLog(const CompiledLanguage& spec):spec_(spec){}
    std::string tria()const{
        const auto& l=spec_.language();
        const std::string ws="[ \\t\\n\\r]*";
        std::string out="hp_program = "+ws+" "+rule(l.start)+" "+ws+";\n";
        for(const auto& s:l.sorts){
            out+=rule(s.name)+" = ";
            bool first=true;
            for(const auto& c:l.constructors)if(c.result==s.name){
                if(!first)out+=" | ";
                first=false;
                out+=ctor(c.name);
            }
            out+=";\n";
        }
        for(const auto& c:l.constructors){
            out+=ctor(c.name)+" = '"+c.name+"' "+ws+" '(' "+ws;
            bool first=true;
            for(const auto& f:c.fields){
                if(!first)out+=" ',' "+ws;
                first=false;
                out+=" "+rule(f.sort)+" "+ws;
            }
            out+=" ')';\n";
        }
        return out+"hp_int = '0' | '-'? [1-9] [0-9]*;\n"
            "hp_nat = '0' | [1-9] [0-9]*;\n"
            "hp_bool = 'true' | 'false';\n";
    }
    std::string neotmg()const{
        const auto& l=spec_.language();
        std::string out="%start main\n%token HPINT /(?:0|-?[1-9][0-9]*)/\n"
            "%token HPNAT /(?:0|[1-9][0-9]*)/\n%token HPBOOL /(?:true|false)/\n"
            "main: ignore(ws) parse(program);\nprogram: "+rule(l.start)+" eof = { 1 * };\n";
        for(const auto& s:l.sorts){
            out+=rule(s.name)+": ";
            bool first=true;
            for(const auto& c:l.constructors)if(c.result==s.name){
                if(!first)out+=" | ";
                first=false;
                out+=ctor(c.name);
            }
            out+=";\n";
        }
        for(const auto& c:l.constructors){
            out+=ctor(c.name)+": <"+c.name+"> <(>";
            for(std::size_t i=0;i<c.fields.size();++i){
                if(i)out+=" <,>";
                out+=" "+literal(c.fields[i].sort)+".arg"+std::to_string(i+1);
            }
            out+=" <)> = { <"+c.name+"(>";
            for(std::size_t i=0;i<c.fields.size();++i){
                if(i)out+=" <,>";
                out+=" arg"+std::to_string(i+1);
            }
            out+=" <)> };\n";
        }
        return out+"ws: << \t\r\n>>;\n";
    }
    std::string model()const{
        const auto& l=spec_.language();
        std::map<std::string,Shape> shapes;
        for(const auto* name:{"Int","Nat","Bool"})shapes.emplace(rule(name),Shape{name,{}});
        shapes.emplace("hp_program",Shape{scalar_name(spec_.denotation(l.start)),{{rule(l.start)}}});
        for(const auto& s:l.sorts){
            Shape shape{scalar_name(s.denotation),{{}}};
            for(const auto& c:l.constructors)if(c.result==s.name)shape.children[0].push_back(ctor(c.name));
            shapes.emplace(rule(s.name),std::move(shape));
        }
        for(const auto& c:l.constructors){
            Shape shape{scalar_name(spec_.denotation(c.result)),{}};
            for(const auto& f:c.fields)shape.children.push_back({rule(f.sort)});
            shapes.emplace(ctor(c.name),std::move(shape));
        }
        return lua_shapes(shapes)+R"LUA(
-- Check the exact constructor tree shape, not just the presence of nodes.
-- This front-end check establishes sorted syntax in this grammar. Numeric
-- execution and arithmetic resource checks are performed by the consumer.
local function numeral(s, neg)
  if s == "0" then return true end
  local i = 1
  if string.sub(s,1,1) == "-" then
     if not neg then return false end
     i = 2
  end
  local n = #s
  if n < i or string.sub(s,i,i) == "0" then return false end
  for j = i,n do
    local b = string.byte(s,j)
    if b < 48 or b > 57 then return false end
  end
  return true
end
local facts = {}
local bad = nil
for i = 0,lshiba30.count()-1 do
  local n = lshiba30.node(i)
  local shape = shapes[n.kind]
  local ok = shape and #n.children == #shape.children
  if ok then
    for j = 1,#n.children do
      local child = lshiba30.node(n.children[j])
      if not child or not shape.children[j][child.kind] then ok = false end
    end
  end
  if n.kind == "hp_int" then ok = ok and numeral(n.text,true) end
  if n.kind == "hp_nat" then ok = ok and numeral(n.text,false) end
  if n.kind == "hp_bool" then ok = ok and (n.text == "true" or n.text == "false") end
  if not ok then
    bad = i
    break
  end
  facts[#facts+1] = '{"node":'..i..',"spelling":"'..shape.type..'"}'
end
if bad ~= nil then
 lshiba30.write('{"status":"invalid","diagnostics":[{"node":'..bad..',"code":"henpeck.cclog.shape","message":"Constructor tree violates generated semantic sort or literal constraints","warning":false}]}')
else
 lshiba30.write('{"status":"checked","types":['..table.concat(facts,",")..']}')
end
)LUA";
    }
    std::string manifest()const{
        // Manifest is a real ShibaCore derived profile. Lua model returns
        // typed frontend facts; no native code or execution is implied.
        return "schema_version: 1\nprovider_abi: 1\nrequires: [parser.tria, script.lua]\nlanguage: HP_"+spec_.language().name+
            "\nextends: ShibaCore\npreprocessing: none\npolicy:\n  imports: false\n  native: false\n  external: false\nsyntax:\n  parser: tria\n  grammar: grammar.tria\n  start: hp_program\nsemantic:\n  engine: lua\n  file: model.lua\n";
    }
    Files generate(const std::vector<Law>& laws={},p::Policy policy={})const{
        auto files=evidence(spec_,laws,policy);
        files.emplace("grammar.tria",tria());
        files.emplace("grammar.nt",neotmg());
        files.emplace("profile.yaml",manifest());
        files.emplace("model.lua",model());
        files.emplace(spec_.language().name+".asdl",DSLGen(spec_).asdl());
        bound_bundle(files,spec_.limits());
        return files;
    }
};
} // namespace henpeck::plugins
