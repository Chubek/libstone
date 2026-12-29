#pragma once
#include "../Language.hpp"

namespace henpeck::plugins {
struct Evaluation {
    p::Type type;
    p::Integer value;
    std::string canonical;
};
class DSLGen {
    const CompiledLanguage& spec_;
    static constexpr std::size_t decimal_limit = 1235;
    struct Reader {
        const CompiledLanguage& m;
        std::string_view input;
        p::Budget budget;
        bool evaluate;
        std::string canonical;
        std::size_t pos=0, nodes=0;
        void trim(){
            while(pos<input.size()&&(input[pos]==' '||input[pos]=='\n'||input[pos]=='\r'||input[pos]=='\t'))++pos;
        }
        void expect(char c){
            trim();
            p::require(pos<input.size()&&input[pos]==c,"constructor punctuation expected");
            canonical+=input[pos++];
        }
        std::string identifier(){
            trim();auto start=pos;
            while(pos<input.size()&&((input[pos]>='A'&&input[pos]<='Z')||(input[pos]>='a'&&input[pos]<='z')||(input[pos]>='0'&&input[pos]<='9')||input[pos]=='_'))++pos;
            auto id=input.substr(start,pos-start);
            p::require(ascii_name(id),"identifier expected");
            canonical+=id;
            return std::string(id);
        }
        p::Integer value(std::string_view sort,std::size_t depth){
            budget.tick();budget.depth(depth);
            p::bounded(depth<=p::structural_depth,"DSL recursion limit");
            p::bounded(nodes++<budget.limits().nodes,"DSL node limit");
            if(scalar(sort)){
                trim();
                if(sort=="Bool"){
                    auto word=identifier();p::require(word=="true"||word=="false","boolean literal expected");
                    return p::Integer(word=="true");
                }
                std::size_t start=pos;
                if(pos<input.size()&&input[pos]=='-'&&sort=="Int")++pos;
                auto digit=pos;
                while(pos<input.size()&&input[pos]>='0'&&input[pos]<='9')++pos;
                p::require(pos>digit,"integer literal expected");
                p::require(input[digit]!='0'||(pos-digit==1&&digit==start),"noncanonical integer literal");
                // Limit decimal parsing work before constructing the bigint.
                p::bounded(pos-start<=decimal_limit&&pos-start-1<=budget.limits().bits,"integer literal length limit");
                auto text=input.substr(start,pos-start);
                canonical+=text;
                return p::checked_integer(p::Integer(std::string(text)),budget);
            }
            auto name=identifier();
            const auto& c=m.constructor(name);
            p::require(c.result==sort,"constructor result sort mismatch");
            expect('(');
            p::Values values;
            bool first=true;
            for(const auto& field:c.fields){
                if(!first)expect(',');
                first=false;
                auto v=value(field.sort,depth+1);
                if(evaluate)values.emplace(p::Term::free(field.name,m.denotation(field.sort)),std::move(v));
            }
            expect(')');
            return evaluate?p::evaluate(c.semantics,values,budget):p::Integer(0);
        }
    };
    Evaluation read(std::string_view input,bool evaluate)const{
        p::bounded(input.size()<=spec_.limits().bytes,"DSL byte limit");
        Reader reader{spec_,input,p::Budget(spec_.limits()),evaluate,{}};
        const auto& start=spec_.language().start;
        auto value=reader.value(start,1);
        reader.trim();
        p::require(reader.pos==input.size(),"trailing input");
        return {spec_.denotation(start),std::move(value),std::move(reader.canonical)};
    }
    static std::string python(p::Limits limits) { std::string result=R"PY(#!/usr/bin/env python3
"""Generated restricted constructor interpreter; not a verified backend."""
import json
from pathlib import Path
import sys

MAX_BYTES = 16 * 1024 * 1024
MAX_NODES = 20000
MAX_DEPTH = 128
MAX_BITS = 4096
MAX_STEPS = 2000000
MAX_DECIMAL = 1235

def bounded(x):
    if x.bit_length() > MAX_BITS:
        raise ValueError("arithmetic bit limit")
    return x

class Runtime:
    def __init__(self, spec, text, canonical=False):
        self.spec, self.text, self.pos, self.nodes, self.steps = spec, text, 0, 0, MAX_STEPS
        self.tokens = [] if canonical else None
    def token(self, text):
        if self.tokens is not None:
            self.tokens.append(text)
    def step(self, cost=1):
        self.steps -= cost
        if self.steps < 0: raise ValueError("step budget")
    def trim(self):
        while self.pos < len(self.text) and self.text[self.pos] in " \t\r\n":
            self.pos += 1
    def accept(self, c):
        self.trim()
        if self.pos < len(self.text) and self.text[self.pos] == c:
            self.pos += 1
            self.token(c)
            return True
        return False
    def expect(self, c):
        if not self.accept(c): raise ValueError("expected " + c)
    def word(self):
        self.trim()
        a = self.pos
        while self.pos < len(self.text) and self.text[self.pos].isascii() and (self.text[self.pos].isalnum() or self.text[self.pos] == "_"):
            self.pos += 1
        word = self.text[a:self.pos]
        if not word or len(word)>64 or not word[0].isalpha(): raise ValueError("identifier expected")
        self.token(word)
        return word
    def operation(self, term, values):
        self.step()
        op, *args = term
        if op == "var": return bounded(values[args[0]])
        if op == "number": return bounded(int(args[0]))
        if op == "bool": return args[0]
        x = self.operation(args[0], values)
        y = self.operation(args[1], values) if len(args)==2 else None
        if op == "add": return bounded(x+y)
        if op == "sub": return bounded(x-y)
        if op == "mul":
            self.step(1+x.bit_length()//16*(1+y.bit_length()//16))
            return bounded(x*y)
        if op == "succ": return bounded(x+1)
        if op == "neg": return bounded(-x)
        if op == "not": return not x
        if op == "and": return x and y
        if op == "or": return x or y
        if op == "imp": return (not x) or y
        if op == "eq": return x==y
        if op == "lt": return x<y
        if op == "le": return x<=y
        raise ValueError("unknown denotation operator")
    def value(self, sort, depth=1):
        self.step()
        self.nodes += 1
        if depth>MAX_DEPTH or self.nodes>MAX_NODES: raise ValueError("syntax limit")
        if sort == "Bool":
            x = self.word()
            if x not in ("true", "false"): raise ValueError("boolean literal expected")
            return x=="true"
        if sort in ("Int", "Nat"):
            self.trim()
            a = self.pos
            if sort=="Int" and self.pos<len(self.text) and self.text[self.pos]=="-":
                self.pos+=1
            digit=self.pos
            while self.pos<len(self.text) and self.text[self.pos] in "0123456789":
                self.pos+=1
            if self.pos==digit: raise ValueError("integer literal expected")
            if self.text[digit]=="0" and (self.pos-digit!=1 or digit!=a):
                raise ValueError("noncanonical integer")
            if self.pos-a>min(MAX_BITS+1,MAX_DECIMAL): raise ValueError("literal size")
            text = self.text[a:self.pos]
            self.token(text)
            return bounded(int(text))
        constructor=self.word()
        c=self.spec["constructors"].get(constructor)
        if not c or c["result"]!=sort: raise ValueError("unknown or ill-typed constructor")
        self.expect("(")
        values={}
        for i,(name,field_sort) in enumerate(c["fields"]):
            if i: self.expect(",")
            values[name]=self.value(field_sort,depth+1)
        self.expect(")")
        if self.tokens is None:
            return self.operation(c["semantics"],values)
    def run(self):
        value=self.value(self.spec["start"])
        self.trim()
        if self.pos!=len(self.text): raise ValueError("trailing input")
        return value if self.tokens is None else "".join(self.tokens)

def main():
    try:
        if sys.argv[1:] not in ([], ["--canonical"]):
            raise ValueError("usage: run.py [--canonical]")
        canonical = bool(sys.argv[1:])
        # Metadata is part of the trusted generated package, not arbitrary
        # executable input. Verify the associated laws separately with hencheck.
        with (Path(__file__).parent / "semantics.json").open("rb") as f:
            raw=f.read(MAX_BYTES+1)
        if len(raw)>MAX_BYTES: raise ValueError("metadata size")
        spec=json.loads(raw)
        raw=sys.stdin.buffer.read(MAX_BYTES+1)
        if len(raw)>MAX_BYTES: raise ValueError("input size")
        val=Runtime(spec,raw.decode("ascii"),canonical).run()
        print(val if canonical else json.dumps(val))
    except (ValueError, KeyError, TypeError, RecursionError, OSError) as exc:
        print("DSL error: " + str(exc), file=sys.stderr)
        return 2
    return 0
if __name__=="__main__": raise SystemExit(main())
)PY";
        const std::map<std::string,std::size_t> values{
            {"MAX_BYTES",limits.bytes},{"MAX_NODES",limits.nodes},{"MAX_DEPTH",std::min(limits.depth,p::structural_depth)},
            {"MAX_BITS",limits.bits},{"MAX_STEPS",limits.steps},{"MAX_DECIMAL",decimal_limit}};
        for(const auto& [key,value]:values){
            auto begin=result.find(key+" = ")+key.size()+3;
            result.replace(begin,result.find('\n',begin)-begin,std::to_string(value));
        }
        return result;
    }
public:
    explicit DSLGen(const CompiledLanguage& spec):spec_(spec){}
    Evaluation evaluate(std::string_view input)const{return read(input,true);}
    std::string canonicalize(std::string_view input)const{return read(input,false).canonical;}
    std::string asdl()const{
        const auto& l=spec_.language();
        std::string out="module HP_"+l.name+" {\n";
        // Scalars are represented as exact canonical lexemes, not machine int.
        for(const auto& sort:l.sorts){
            out+="    s_"+sort.name+" = ";
            bool first=true;
            for(const auto& c:l.constructors)if(c.result==sort.name){
                if(!first)out+=" | ";
                first=false;
                out+="C_"+c.name;
                if(!c.fields.empty()){
                    out+="(";
                    for(std::size_t i=0;i<c.fields.size();++i){
                        if(i)out+=", ";
                        const auto& f=c.fields[i];
                        out+=(scalar(f.sort)?"string":"s_"+f.sort)+" f_"+f.name;
                    }
                    out+=")";
                }
            }
            out+="\n";
        }
        return out+"}\n";
    }
    Files generate(const std::vector<Law>& laws={},p::Policy policy={})const{
        auto files=evidence(spec_,laws,policy);
        files.emplace(spec_.language().name+".asdl",asdl());
        files.emplace("run.py",python(spec_.limits()));
        bound_bundle(files,spec_.limits());
        return files;
    }
};
} // namespace henpeck::plugins
