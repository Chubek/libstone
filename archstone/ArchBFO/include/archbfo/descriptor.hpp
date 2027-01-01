#pragma once
#include "expression.hpp"
#include <set>
#include <functional>
namespace archbfo {
struct Mapping { std::string key; unsigned string=0; std::vector<Expr> args; };
struct Table {
    std::string name,record,parent;
    Expr offset,count,stride,when=constant(1);
    bool until=false;std::vector<Expr> checks;
    Role role=Role::none;std::vector<Mapping> maps;
};
enum class RelocField : unsigned { plain, a64_branch26, a64_imm19, a64_imm14, a64_adr21, a64_page21, a64_lo12, rv_branch, rv_jal, rv_hi20, rv_lo12i, rv_lo12s, rv_call };
inline constexpr std::string_view reloc_field_names[] = {"plain", "a64_branch26", "a64_imm19", "a64_imm14", "a64_adr21", "a64_page21", "a64_lo12", "rv_branch", "rv_jal", "rv_hi20", "rv_lo12i", "rv_lo12s", "rv_call"};
struct Reloc {
    U machine=0,id=0;std::string name;
    unsigned width=0;bool sign=false;int s=0,a=0,p=0;
    RelocField field=RelocField::plain;unsigned bias=0;bool instruction=false;
};
struct LayoutStep {
    enum class Kind { reserve, blob, field };
    Kind kind=Kind::reserve;std::string name;Expr a,b,c;unsigned width=0;
};
struct LayoutRecipe { std::string name;std::vector<LayoutStep> steps; };
struct Descriptor {
    std::string name;Endian endian=Endian::little;unsigned bits=0;bool fallback=false;
    std::vector<Expr> probes,checks;
    std::vector<std::pair<std::string,Expr>> variables;
    std::vector<LayoutRecipe> layouts;
    std::vector<Record> records;std::vector<Table> tables;std::vector<Reloc> relocations;
    const Record& record(std::string_view n)const {for(auto& r:records)if(r.name==n)return r;throw Error("unknown record "+std::string(n));}
};
inline Role role(std::string_view s){
    if(s=="section")return Role::section;
    if(s=="symbol")return Role::symbol;
    if(s=="relocation")return Role::relocation;
    if(s=="segment")return Role::segment;
    if(s=="member")return Role::member;
    if(s=="none")return Role::none;
    throw Error("unknown table role");
}
inline void verify_expr(const Expr& e,unsigned depth=0) {
    require(depth<128,"expression depth");auto op=e.op;
    unsigned n=0;
    if(op=="#"||op.starts_with("$"))n=0;
    else if(op=="!"||op=="u8"||op=="u16"||op=="u32"||op=="u64"||op=="uleb"||op=="uleb_len"||op=="line_size"||op=="line_span")n=1;
    else if(op=="if")n=3;
    else if(op=="scan")n=4;
    else {require(Parser::precedence(op)||op=="align"||op=="decimal"||op=="decimalz"||op=="hex"||op=="sum8"||op=="hexsum"||op=="elf_tls_reloc"||op=="pe_rva"||op=="pe_pointer_count","unknown expression operator");n=2;}
    require(e.args.size()==n,"expression arity");
    for(auto& child:e.args)verify_expr(child,depth+1);
}
inline void validate(const Descriptor& d) {
    require(!d.name.empty()&&(d.bits==16||d.bits==32||d.bits==64),"invalid format name/address width");
    require(d.fallback||!d.probes.empty(),"missing probe");
    std::set<std::string> names;
    for(auto& p:d.probes)verify_expr(p);
    for(auto& p:d.checks)verify_expr(p);
    for(auto& [key,expr]:d.variables){require(key!="size"&&names.insert(key).second,"duplicate variable");verify_expr(expr);}
    names.clear();
    for(auto& r:d.records) {
        require(r.size&&names.insert(r.name).second,"invalid or duplicate record");
        std::set<std::string> fields;std::vector<Range> ranges;
        for(auto& f:r.fields){
            require(f.width==1||f.width==2||f.width==4||f.width==8,"invalid field width");
            require(f.name!="pos"&&f.name!="ordinal"&&f.name!="index","reserved field name");
            require(f.offset<=r.size&&f.width<=r.size-f.offset&&fields.insert(f.name).second,"invalid record field");
            for(auto& x:ranges)require(f.offset>=x.offset+x.size||x.offset>=f.offset+f.width,"overlapping fields");
            ranges.push_back({f.offset,f.width});
        }
    }
    names.clear();
    for(auto& t:d.tables){
        (void)d.record(t.record);
        require(t.parent.empty()||names.contains(t.parent),"table parent must precede child");
        require(names.insert(t.name).second,"duplicate table");
        verify_expr(t.offset);verify_expr(t.count);verify_expr(t.stride);verify_expr(t.when);for(auto& x:t.checks)verify_expr(x);
        std::set<std::string> keys;
        for(auto& m:t.maps){require(keys.insert(m.key).second&&m.args.size()==(m.string==1?3u:m.string==2?2u:m.string==3?6u:1u),"bad mapping");for(auto& e:m.args)verify_expr(e);}
    }
    names.clear();
    for(auto& layout:d.layouts){
        require(names.insert(layout.name).second,"duplicate layout");
        std::set<std::string> regions;
        for(auto& step:layout.steps){
            verify_expr(step.a);verify_expr(step.b);verify_expr(step.c);
            if(step.kind==LayoutStep::Kind::field)require(step.width==1||step.width==2||step.width==4||step.width==8,"invalid layout field");
            else require(regions.insert(step.name).second,"duplicate layout region");
        }
    }
    std::set<std::pair<U,U>> ids;
    for(auto& r:d.relocations){
        require(ids.emplace(r.machine,r.id).second&&(r.width==1||r.width==2||r.width==4||r.width==8)&&r.s>=-1&&r.s<=1&&r.a>=-1&&r.a<=1&&r.p>=-1&&r.p<=1,"bad relocation");
        require(unsigned(r.field)<std::size(reloc_field_names)&&r.bias<=16&&(!r.bias||r.p==-1),"bad relocation field/bias");
        if(r.field!=RelocField::plain){
            require(r.instruction&&r.width==(r.field==RelocField::rv_call?8u:4u)&&!r.bias,"encoded relocation requires an instruction field");
            require(r.s==1&&r.a==1&&r.p==(r.field==RelocField::a64_lo12?0:-1),"unsupported encoded relocation expression");
        }
    }
}
class DescriptorParser:public Parser {
    void block_expr(std::vector<Expr>& out){expect("{");while(!accept("}")){out.push_back(expression());expect(";");}}
    unsigned width(){auto s=take();require(s=="u8"||s=="u16"||s=="u32"||s=="u64","expected unsigned integer type");return unsigned(number(s.substr(1)))/8;}
    Record record(){
        Record r;r.name=id();r.size=integer();expect("{");
        while(!accept("}")){Field f;f.name=id();expect(":");f.width=width();expect("@");f.offset=integer();expect(";");r.fields.push_back(std::move(f));}
        return r;
    }
    Table table(){
        Table t;t.name=id();t.record=id();expect("at");t.offset=expression();if(accept("until"))t.until=true;else expect("count");t.count=expression();expect("stride");t.stride=expression();
        if(accept("from")){t.parent=id();if(accept("when"))t.when=expression();}
        if(accept("as"))t.role=role(id());
        expect("{");while(!accept("}")){
            if(accept("assert")){t.checks.push_back(expression());expect(";");continue;}
            Mapping m;m.key=id();expect("=");if(accept("str")){m.string=true;expect("(");m.args.push_back(expression());expect(",");m.args.push_back(expression());expect(",");m.args.push_back(expression());expect(")");}
            else if(accept("choose_str")){m.string=3;expect("(");for(unsigned i=0;i<6;++i){if(i)expect(",");m.args.push_back(expression());}expect(")");}
            else if(accept("fixed")){m.string=2;expect("(");m.args.push_back(expression());expect(",");m.args.push_back(expression());expect(")");}
            else m.args.push_back(expression());
            expect(";");t.maps.push_back(std::move(m));
        }return t;
    }
    LayoutRecipe layout(){
        LayoutRecipe x;x.name=id();expect("{");
        while(!accept("}")){
            LayoutStep s;s.a=constant(0);s.b=constant(0);s.c=constant(0);
            if(accept("reserve")){s.kind=LayoutStep::Kind::reserve;s.name=id();expect("size");s.a=expression();expect("align");s.b=expression();}
            else if(accept("blob")){s.kind=LayoutStep::Kind::blob;s.name=id();expect("align");s.b=expression();}
            else if(accept("field")){s.kind=LayoutStep::Kind::field;s.width=width();expect("at");s.a=expression();expect("=");s.c=expression();}
            else throw Error("unknown layout step");
            expect(";");x.steps.push_back(std::move(s));
        }return x;
    }
    Reloc reloc(){
        Reloc r;r.name=id();expect("machine");r.machine=integer();expect("id");r.id=integer();expect("encoding");r.sign=accept("signed");if(!r.sign)expect("unsigned");r.width=width();
        expect("expression");int sign=1;
        if(accept("-"))sign=-1;
        std::set<std::string> seen;
        for(;;){auto key=id();require(seen.insert(key).second,"repeated relocation term");if(key=="S")r.s=sign;else if(key=="A")r.a=sign;else if(key=="P")r.p=sign;else throw Error("unknown relocation term");
            if(accept("+"))sign=1;else if(accept("-"))sign=-1;else break;
        }
        if(accept("field")){
            auto name=id();unsigned n=0;
            while(n<std::size(reloc_field_names)&&name!=reloc_field_names[n])++n;
            require(n<std::size(reloc_field_names),"unknown relocation field");r.field=RelocField(n);r.instruction=true;
        }
        if(accept("bias")){auto n=integer();require(n<=16,"relocation bias limit");r.bias=unsigned(n);}
        if(accept("instruction"))r.instruction=true;
        expect(";");return r;
    }
public:
    using Parser::Parser;
    Descriptor parse(const std::function<Descriptor(std::string_view)>& resolver={}){
        Descriptor d;expect("format");auto name=id();
        if(accept("extends")){require(bool(resolver),"descriptor inheritance requires resolver");d=resolver(id());}
        d.name=std::move(name);expect("{");
        while(!accept("}")){
            if(accept("clear")){
                auto part=id();
                if(part=="probe")d.probes.clear();else if(part=="validate")d.checks.clear();
                else if(part=="variables")d.variables.clear();else if(part=="records")d.records.clear();
                else if(part=="tables")d.tables.clear();else if(part=="relocations")d.relocations.clear();
                else if(part=="layouts")d.layouts.clear();else throw Error("unknown clear group");
                expect(";");
            }
            else if(accept("endian")){if(accept("little"))d.endian=Endian::little;else{expect("big");d.endian=Endian::big;}expect(";");}
            else if(accept("address_width")){auto bits=integer();require(bits<=64,"address width overflow");d.bits=unsigned(bits);expect(";");}
            else if(accept("fallback")){d.fallback=true;expect(";");}
            else if(accept("probe"))block_expr(d.probes);
            else if(accept("validate"))block_expr(d.checks);
            else if(accept("let")){auto n=id();expect("=");auto e=expression();expect(";");d.variables.emplace_back(std::move(n),std::move(e));}
            else if(accept("record"))d.records.push_back(record());
            else if(accept("table"))d.tables.push_back(table());
            else if(accept("layout"))d.layouts.push_back(layout());
            else if(accept("reloc"))d.relocations.push_back(reloc());
            else throw Error("unknown declaration "+std::string(peek()));
        }require(peek().empty(),"trailing descriptor tokens");validate(d);return d;
    }
};
inline Descriptor compile(std::string_view s,Limits l={}){return DescriptorParser(s,l).parse();}
inline Descriptor derive(std::string_view s,const std::function<Descriptor(std::string_view)>& resolver,Limits l={}){
    return DescriptorParser(s,l).parse(resolver);
}
}
