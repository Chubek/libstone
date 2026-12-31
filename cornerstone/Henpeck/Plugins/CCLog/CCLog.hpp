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
    struct Shape {
        std::string type;
        bool syntax_node;
        std::vector<std::vector<std::string>> children;
    };
    static std::string lua_shapes(const std::map<std::string,Shape>& shapes){
        std::string out="local shapes = {\n";
        for(const auto& [name,shape]:shapes){
            out+=" ["+q(name)+"]={type="+q(shape.type)+",syntax_node="+
                (shape.syntax_node?"true":"false")+",children={";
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
    // LLSynth uses the same sorted constructor grammar, with names assigned
    // by index so user constructor/sort names cannot collide with directives.
    // The result is a flat vector of canonical tokens, not executable code.
    std::string llsynth()const{
        const auto& l=spec_.language();
        std::map<std::string,std::string> rules{{"Int","HpInt"},{"Nat","HpNat"},{"Bool","HpBool"}};
        for(std::size_t i=0;i<l.sorts.size();++i)
            rules.emplace(l.sorts[i].name,"HpSort"+std::to_string(i));
        std::string out=".language "+q(l.name+"CCLog")+"\n.import std.ArchIRGen as IRGen\n.start HpProgram\n"
            ".token HpUnsigned: String = /0|[1-9][0-9]*/\n"
            ".token HpNegative: String = /-[1-9][0-9]*/\n"
            ".skip /[ \\t\\n\\r]+/\n"
            ".rule HpProgram\n'syntax: v:"+rules.at(l.start)+" EOF\n'semantics: return $v;\n.end\n";
        // Only emit reachable sorts and scalars. LLSynth otherwise warns
        // about unused rules for languages that do not use all scalar types.
        std::set<std::string> reachable{l.start};
        for(bool changed=true;changed;){
            changed=false;
            for(const auto& c:l.constructors)if(reachable.count(c.result))
                for(const auto& f:c.fields)changed=reachable.insert(f.sort).second||changed;
        }
        if(reachable.count("Int"))out+=".rule HpInt\n'syntax: v:(HpUnsigned | HpNegative)\n'semantics: return [$v];\n.end\n";
        if(reachable.count("Nat"))out+=".rule HpNat\n'syntax: v:HpUnsigned\n'semantics: return [$v];\n.end\n";
        if(reachable.count("Bool"))out+=".rule HpBool\n'syntax: v:(\"true\" | \"false\")\n'semantics: return [$v];\n.end\n";
        for(const auto& sort:l.sorts)if(reachable.count(sort.name)){
            out+=".rule "+rules.at(sort.name)+"\n'syntax: v:(";
            bool first=true;
            for(std::size_t i=0;i<l.constructors.size();++i)if(l.constructors[i].result==sort.name){
                if(!first)out+=" | ";
                first=false;
                out+="HpCtor"+std::to_string(i);
            }
            out+=")\n'semantics: return $v;\n.end\n";
        }
        for(std::size_t i=0;i<l.constructors.size();++i){
            const auto& c=l.constructors[i];
            if(!reachable.count(c.result))continue;
            out+=".rule HpCtor"+std::to_string(i)+"\n'syntax: "+q(c.name)+" \"(\"";
            for(std::size_t j=0;j<c.fields.size();++j){
                if(j)out+=" \",\"";
                out+=" f"+std::to_string(j)+":"+rules.at(c.fields[j].sort);
            }
            out+=" \")\"\n'semantics: return IRGen:constructorTokens("+q(c.name)+", [";
            for(std::size_t j=0;j<c.fields.size();++j){
                if(j)out+=", ";
                out+="$f"+std::to_string(j);
            }
            out+="]);\n.end\n";
        }
        return out;
    }
    std::string model()const{
        const auto& l=spec_.language();
        std::map<std::string,Shape> shapes;
        for(const auto* name:{"Int","Nat","Bool"})shapes.emplace(rule(name),Shape{name,true,{}});
        shapes.emplace("hp_program",Shape{scalar_name(spec_.denotation(l.start)),false,{{rule(l.start)}}});
        for(const auto& s:l.sorts){
            Shape shape{scalar_name(s.denotation),false,{{}}};
            for(const auto& c:l.constructors)if(c.result==s.name)shape.children[0].push_back(ctor(c.name));
            shapes.emplace(rule(s.name),std::move(shape));
        }
        for(const auto& c:l.constructors){
            Shape shape{scalar_name(spec_.denotation(c.result)),true,{}};
            for(const auto& f:c.fields)shape.children.push_back({rule(f.sort)});
            shapes.emplace(ctor(c.name),std::move(shape));
        }
        return lua_shapes(shapes)+
            "local max_nodes = "+std::to_string(spec_.limits().nodes)+"\n"+
            "local max_depth = "+std::to_string(std::min(spec_.limits().depth,p::structural_depth))+"\n"+R"LUA(
-- The Tria provider exposes one postorder tree. Verify coverage and
-- parent uniqueness as well as local arity and sort constraints.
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
local count = lshiba30.count()
local facts, kinds, parents, depths = {}, {}, {}, {}
local syntax_nodes = 0
local bad, limited = nil, false
for i = 0,count-1 do
  local n = lshiba30.node(i)
  local shape = n and shapes[n.kind]
  local ok = shape and #n.children == #shape.children and
             ((n.kind == "hp_program") == (i == count-1))
  local depth = 0
  if ok then
    for j = 1,#n.children do
      local child = n.children[j]
      local kind = kinds[child]
      if not kind or parents[child] or not shape.children[j][kind] then
        ok = false
        break
      end
      parents[child] = true
      if depths[child] > depth then depth = depths[child] end
    end
  end
  if ok and n.kind == "hp_int" then ok = numeral(n.text,true) end
  if ok and n.kind == "hp_nat" then ok = numeral(n.text,false) end
  if ok and n.kind == "hp_bool" then ok = n.text == "true" or n.text == "false" end
  if not ok then
    bad = i
    break
  end
  if shape.syntax_node then
    depth = depth + 1
    syntax_nodes = syntax_nodes + 1
  end
  if depth > max_depth or syntax_nodes > max_nodes then
    bad, limited = i, true
    break
  end
  kinds[i], depths[i] = n.kind, depth
  facts[#facts+1] = '{"node":'..i..',"spelling":"'..shape.type..'"}'
end
if bad == nil then
  for i = 0,count-2 do
    if not parents[i] then
      bad = i
      break
    end
  end
end
if count == 0 then
  lshiba30.write('{"status":"invalid","diagnostics":[{"code":"henpeck.cclog.shape","message":"Missing constructor tree","warning":false}]}')
elseif limited then
  lshiba30.write('{"status":"incomplete","diagnostics":[{"node":'..bad..',"code":"henpeck.cclog.limit","message":"Constructor tree exceeds the generated node or depth limit","warning":true}]}')
elseif bad ~= nil then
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
        files.emplace("frontend.llsynth",llsynth());
        files.emplace("lowering.json",spec_.manifest(true));
        files.emplace("profile.yaml",manifest());
        files.emplace("model.lua",model());
        files.emplace(spec_.language().name+".asdl",DSLGen(spec_).asdl());
        bound_bundle(files,spec_.limits());
        return files;
    }
};
} // namespace henpeck::plugins
