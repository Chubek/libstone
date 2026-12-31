#pragma once
#include "object.hpp"
#include <charconv>
#include <sstream>
namespace p8code {
inline Word parse_word(std::string_view s) {
    int base=10;if(s.starts_with("0x")){s.remove_prefix(2);base=16;}
    Word n=0;auto r=std::from_chars(s.data(),s.data()+s.size(),n,base);
    require(!s.empty()&&r.ec==std::errc{}&&r.ptr==s.data()+s.size(),"invalid unsigned integer");return n;
}
inline std::int64_t parse_signed(std::string_view s) {
    std::int64_t n=0;auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    require(!s.empty()&&r.ec==std::errc{}&&r.ptr==s.data()+s.size(),"invalid signed immediate");return n;
}
class Tokens {
    std::istringstream input_;
public:
    explicit Tokens(std::string s):input_(std::move(s)){}
    std::string get() {std::string s;require(bool(input_>>s),"missing token");return s;}
    bool next(std::string& s){return bool(input_>>s);}
    Word word(){return parse_word(get());}
    Id id(){auto x=word();require(x<none,"ID overflow");return static_cast<Id>(x);}
    std::vector<Id> ids(){auto n=word();require(n<=max_items,"vector limit");std::vector<Id> v;while(n--)v.push_back(id());return v;}
    void end(){std::string s;require(!next(s),"unexpected token");}
};
inline Module assemble(std::string_view text) {
    require(text.size()<=max_bytes,"assembly size limit");std::istringstream in{std::string(text)};
    Module m; Function* f=nullptr; Block* b=nullptr;bool seen_header=false,seen_entry=false;
    std::string line;std::size_t ln=0,codes=0;
    while(std::getline(in,line)) {
        ++ln;auto comment=line.find(';');if(comment!=std::string::npos)line.resize(comment);
        Tokens t(line);std::string directive;if(!t.next(directive))continue;
        try {
            if(directive==".features"){require(!f&&!seen_header,"misplaced/duplicate features");m.required=t.word();m.optional=t.word();seen_header=true;}
            else if(directive==".entry"){require(!f&&!seen_entry,"misplaced/duplicate entry");m.entry=t.id();seen_entry=true;}
            else if(directive==".type"){
                require(!f&&m.types.size()<max_items,"type declaration limit/misplaced");auto k=t.get();Type ty{};
                if(k=="own"||k=="closure"||k=="builder"||k=="buffer"||k=="fn"||k=="fnmut"||k=="future"||k=="tx"||k=="rx"){ty.kind=k=="own"?Kind::own:k=="closure"?Kind::closure:k=="builder"?Kind::builder:k=="buffer"?Kind::buffer:k=="fn"?Kind::closure_shared:k=="fnmut"?Kind::closure_mut:k=="future"?Kind::future:k=="tx"?Kind::tx:Kind::rx;ty.arg=t.id();}
                else if(k=="set64"){ty.kind=Kind::set64;ty.arg=u8;}
                else if(k=="record"){ty.kind=Kind::record;ty.variants.push_back(t.ids());}
                else if(k=="sum"){ty.kind=Kind::sum;auto n=t.word();require(n<=max_items,"variant limit");while(n--)ty.variants.push_back(t.ids());}
                else throw Error("unknown type constructor");
                m.types.push_back(std::move(ty));
            } else if(directive==".const"){require(!f&&m.constants.size()<max_items,"constant limit/misplaced");m.constants.push_back({t.id(),t.word()});}
            else if(directive==".sig"){require(!f&&m.signatures.size()<max_items,"signature limit/misplaced");m.signatures.push_back({t.ids(),t.ids()});}
            else if(directive==".func"||directive==".async"){require(!f&&m.functions.size()<max_items,"function limit/nesting");
                m.functions.push_back({t.id(),t.ids(),t.ids(),{}, {},directive==".async",{}});f=&m.functions.back();b=nullptr;}
            else if(directive==".resume"){require(f&&f->async&&!b&&f->resumes.size()<max_items,"misplaced resume");
                auto p=t.get();auto pending=p=="-"?none:parse_word(p);require(pending<=none,"pending ID overflow");f->resumes.push_back({static_cast<Id>(pending),t.id()});}
            else if(directive==".case"){require(f&&!b&&f->case_tables.size()<max_items,"case table must precede blocks");f->case_tables.push_back(t.ids());}
            else if(directive==".block"){require(f&&f->blocks.size()<max_items,"block outside function/limit");
                Block x;auto n=t.word();require(n<=max_stack,"block arity limit");
                while(n--){auto v=t.get();auto c=v.find(':');auto ty=parse_word(v.substr(0,c));require(ty<none,"type ID overflow");
                    auto vr=c==std::string::npos?Word{none}:parse_word(v.substr(c+1));require(vr<=none,"variant ID overflow");
                    x.input.push_back({static_cast<Id>(ty),static_cast<Id>(vr)});}
                f->blocks.push_back(std::move(x));b=&f->blocks.back();}
            else if(directive==".end"){require(f,"unmatched end");f=nullptr;b=nullptr;}
            else {
                require(b&&codes++<max_code,"instruction outside block/limit");auto info=lookup(directive);require(info,"unknown mnemonic");
                Instruction i{info->code,{}};auto kinds=info->operands;
                while(!kinds.empty()) {
                    auto c=kinds.find(',');auto k=kinds.substr(0,c);
                    if(k=="integer_immediate")i.args.push_back(parse_signed(t.get()));else i.args.push_back(t.id());
                    if(c==std::string_view::npos)break;
                    kinds.remove_prefix(c+1);
                }
                b->code.push_back(std::move(i));
            }
            t.end();
        } catch(const Error& e){throw Error("assembly line "+std::to_string(ln)+": "+e.what());}
    }
    require(!f,"unclosed function");validate_catalogue(m);return m;
}
inline std::string disassemble(const Module& m) {
    validate_catalogue(m);std::ostringstream s;
    s<<".features "<<m.required<<' '<<m.optional<<"\n.entry "<<m.entry<<'\n';
    auto list=[&](const std::vector<Id>& v){s<<v.size();for(auto x:v)s<<' '<<x;};
    for(Id i=9;i<m.types.size();++i) {
        const auto& t=m.types[i];s<<".type ";
        if(t.kind==Kind::own||closure_kind(t.kind)||t.kind==Kind::builder||t.kind==Kind::buffer||t.kind==Kind::future||t.kind==Kind::tx||t.kind==Kind::rx)s<<(t.kind==Kind::own?"own ":t.kind==Kind::closure?"closure ":t.kind==Kind::builder?"builder ":t.kind==Kind::buffer?"buffer ":t.kind==Kind::closure_shared?"fn ":t.kind==Kind::closure_mut?"fnmut ":t.kind==Kind::future?"future ":t.kind==Kind::tx?"tx ":"rx ")<<t.arg;
        else if(t.kind==Kind::set64)s<<"set64";
        else if(t.kind==Kind::record){s<<"record ";list(t.variants[0]);}
        else {s<<"sum "<<t.variants.size();for(const auto& v:t.variants){s<<' ';list(v);}}
        s<<" ; "<<i<<'\n';
    }
    for(auto c:m.constants)s<<".const "<<c.type<<' '<<c.bits<<'\n';
    for(const auto& x:m.signatures){s<<".sig ";list(x.params);s<<' ';list(x.results);s<<'\n';}
    for(const auto& f:m.functions){
        s<<(f.async?".async ":".func ")<<f.signature<<' ';list(f.captures);s<<' ';list(f.locals);s<<'\n';
        for(auto r:f.resumes)s<<".resume "<<(r.pending==none?"-":std::to_string(r.pending))<<' '<<r.ready<<'\n';
        for(const auto& tab:f.case_tables){s<<".case ";list(tab);s<<'\n';}
        for(const auto& b:f.blocks){
            s<<".block "<<b.input.size();
            for(auto x:b.input){s<<' '<<x.type;if(x.variant!=none)s<<':'<<x.variant;}s<<'\n';
            for(const auto& i:b.code){s<<"  "<<lookup(i.op)->name;for(auto a:i.args)s<<' '<<a;s<<'\n';}
        }
        s<<".end\n";
    }
    return s.str();
}
} // namespace p8code
