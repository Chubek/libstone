#include <kernir/backend.hpp>
#include <charconv>
#include <map>
namespace am8::kernir {
namespace {
void byte(std::string& s,unsigned x){s+=char(x&255);}
void uleb(std::string& s,std::uint32_t x){do{auto b=x&127;x>>=7;byte(s,b|(x?128:0));}while(x);}
void sleb(std::string& s,std::int32_t x){bool more;do{auto b=unsigned(x)&127;x>>=7;more=!((x==0&&!(b&64))||(x==-1&&(b&64)));byte(s,b|(more?128:0));}while(more);}
void str(std::string& s,std::string_view x){if(x.size()>UINT32_MAX)throw Error("Wasm string too long");uleb(s,static_cast<std::uint32_t>(x.size()));s+=x;}
void section(std::string& s,unsigned id,std::string_view payload){byte(s,id);str(s,payload);}
bool i32(const Json& t){
    if(!t.is_object()||!t.contains("pointers")||!t["pointers"].is_number_integer()||
       !t.contains("has_extent")||!t["has_extent"].is_boolean()||
       !t.contains("unsigned")||!t["unsigned"].is_boolean()||
       !t.contains("spelling")||!t["spelling"].is_string())return false;
    const auto spelling=t["spelling"].get<std::string>();
    return t["pointers"]==0&&!t["has_extent"].get<bool>()&&
        ((spelling=="int"&&!t["unsigned"].get<bool>())||
         (spelling=="unsigned int"&&t["unsigned"].get<bool>()));
}
struct Function {
    const Module& m;
    std::map<std::int64_t,unsigned> params;
    std::string code;
    [[noreturn]] void reject(const Node& n)const{throw Error("Wasm i32 subset rejects "+n.kind+" at "+n.origin.file+":"+std::to_string(n.origin.line));}
    void expr(std::uint32_t id){
        const auto& n=m.nodes[id];
        if(n.kind=="group"&&n.children.size()==1){expr(n.children[0]);return;}
        if(!i32(n.type))reject(n);
        if(n.kind=="identifier"&&params.contains(n.declaration)){
            const auto& decl=m.nodes[static_cast<std::size_t>(n.declaration)];
            if(n.text!=decl.text||n.type!=decl.type)reject(n);
            byte(code,0x20);uleb(code,params.at(n.declaration));return;
        }
        if(n.kind=="number"){
            std::int32_t x=0;auto r=std::from_chars(n.text.data(),n.text.data()+n.text.size(),x);
            if(r.ec==std::errc{}&&r.ptr==n.text.data()+n.text.size()){
                byte(code,0x41);sleb(code,x);return;
            }
        }
        if(n.kind=="unary"&&n.children.size()==1) {
            const auto& operand=m.nodes[n.children[0]];
            if(!i32(operand.type))reject(n);
            if(n.text=="+"){expr(n.children[0]);return;}
            if(n.text=="-"){byte(code,0x41);sleb(code,0);expr(n.children[0]);byte(code,0x6b);return;}
            if(n.text=="~"){expr(n.children[0]);byte(code,0x41);sleb(code,-1);byte(code,0x73);return;}
            if(n.text=="!"){expr(n.children[0]);byte(code,0x45);return;}
        }
        if(n.kind=="binary"&&n.children.size()==2) {
            const auto& a=m.nodes[n.children[0]],&b=m.nodes[n.children[1]];
            if(!i32(a.type)||!i32(b.type))reject(n);
            if(n.text=="&&"||n.text=="||") {
                // A value-producing if preserves C's short-circuit evaluation.
                expr(n.children[0]);byte(code,0x04);byte(code,0x7f);
                if(n.text=="&&") {
                    expr(n.children[1]);byte(code,0x45);byte(code,0x45);
                    byte(code,0x05);byte(code,0x41);sleb(code,0);
                } else {
                    byte(code,0x41);sleb(code,1);
                    byte(code,0x05);expr(n.children[1]);byte(code,0x45);byte(code,0x45);
                }
                byte(code,0x0b);return;
            }
            // Usual arithmetic conversions choose unsigned when either i32
            // operand is unsigned. Shifts instead use the promoted left type.
            bool u=a.type.at("unsigned").get<bool>()||
                ((n.text!="<<"&&n.text!=">>")&&b.type.at("unsigned").get<bool>());
            std::map<std::string,unsigned> ops={{"+",0x6a},{"-",0x6b},{"*",0x6c},{"/",u?0x6eu:0x6du},{"%",u?0x70u:0x6fu},
                {"&",0x71},{"|",0x72},{"^",0x73},{"<<",0x74},{">>",u?0x76u:0x75u},
                {"==",0x46},{"!=",0x47},{"<",u?0x49u:0x48u},{">",u?0x4bu:0x4au},
                {"<=",u?0x4du:0x4cu},{">=",u?0x4fu:0x4eu}};
            auto op=ops.find(n.text);if(op==ops.end())reject(n);
            expr(n.children[0]);expr(n.children[1]);byte(code,op->second);return;
        }
        reject(n);
    }
    // Returns whether every path through this statement returns. All children
    // are still checked, including unreachable ones, so unsupported C is not
    // silently accepted simply because it follows a return.
    bool statement(std::uint32_t id) {
        const auto& n=m.nodes[id];
        if(n.kind=="return"&&n.children.size()==1) {
            expr(n.children[0]);byte(code,0x0f);return true;
        }
        if(n.kind=="compound") {
            bool returns=false;
            for(auto child:n.children) {
                bool child_returns=statement(child);
                returns=returns||child_returns;
            }
            return returns;
        }
        if(n.kind=="if"&&(n.children.size()==2||n.children.size()==3)) {
            expr(n.children[0]);
            byte(code,0x04);byte(code,0x40); // void if
            bool yes=statement(n.children[1]);
            bool no=false;
            if(n.children.size()==3) {
                byte(code,0x05);
                no=statement(n.children[2]);
            }
            byte(code,0x0b);
            return yes&&no;
        }
        reject(n);
    }
    std::string build(const Export& e){
        const auto& n=m.nodes[e.node];
        if(!e.definition||e.variadic||e.call_abi!="c-default"||n.kind!="function"||
           n.text!=e.name||!i32(n.type))reject(n);
        for(auto& p:e.parameters)if(!i32(p.type))reject(n);
        std::uint32_t body=UINT32_MAX;
        for(auto i:n.children) {
            const auto& c=m.nodes[i];if(c.kind=="compound")body=i;
            if(c.kind=="declarator")for(auto j:c.children)if(m.nodes[j].kind=="parameters")
                for(auto k:m.nodes[j].children)if(m.nodes[k].kind=="parameter") {
                    auto index=params.size();
                    if(index>=e.parameters.size()||m.nodes[k].text.empty()||
                       m.nodes[k].text!=e.parameters[index].name||
                       m.nodes[k].type!=e.parameters[index].type)reject(m.nodes[k]);
                    params[k]=unsigned(params.size());
                }
        }
        if(body==UINT32_MAX||params.size()!=e.parameters.size())reject(n);
        byte(code,0); // zero local groups
        if(!statement(body))reject(m.nodes[body]);
        // The structured fallthrough is unreachable by the checked return
        // analysis; make this explicit to the Wasm validator.
        byte(code,0x00);byte(code,0x0b);return code;
    }
};
}
Artifact wasm32(const Module& m,const BackendRequest&) {
    verify(m);
    if(m.evidence.value("semantic_status",std::string{})!="checked"||
       !m.target.contains("int_bits")||m.target["int_bits"]!=32||m.exports.empty())
        throw Error("Wasm backend requires checked 32-bit C int semantics");
    std::string output("\0asm\1\0\0\0",8),types,functions,exports,code;
    auto n=static_cast<std::uint32_t>(m.exports.size());
    uleb(types,n);uleb(functions,n);uleb(exports,n);uleb(code,n);
    for(std::uint32_t i=0;i<n;i++) {
        const auto& e=m.exports[i];Function f{m,{},{}};
        auto body=f.build(e);
        byte(types,0x60);uleb(types,static_cast<std::uint32_t>(e.parameters.size()));
        for(std::size_t k=0;k<e.parameters.size();k++)byte(types,0x7f);
        uleb(types,1);byte(types,0x7f);uleb(functions,i);
        str(exports,e.name);byte(exports,0);uleb(exports,i);str(code,body);
    }
    section(output,1,types);section(output,3,functions);section(output,7,exports);section(output,10,code);
    return {"application/wasm",std::move(output)};
}
} // namespace am8::kernir
