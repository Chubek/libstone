#include "ccamr/ccamr.hpp"
#include "system.hpp"
#include "web.hpp"
#include "manifest.hpp"
extern const char libraries[], driver[];
extern "C" {
#include "TillyAST.h"
#include "mulib-peg.h"
#include "mulib-markup-tree.h"
tilly_program_t tilly_parse(const char *, tilly_arena *, size_t *);
}
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>

namespace {
bool daemon_mode = false;
using Args = std::span<const ccamr::Value>;
using Value = ccamr::Value;
using Peg = std::unique_ptr<mulib_peg_t, decltype(&mulib_peg_destroy)>;
std::vector<Peg> grammars;
mulib_mkir_tree_t tree{};

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    if (in.bad()) throw std::runtime_error("cannot read " + path);
    return bytes.str();
}
const std::string& str(Args args, size_t i) {
    if (i >= args.size() || !args[i].as_string()) throw std::runtime_error("expected a string");
    return *args[i].as_string();
}
size_t index(Args args, size_t i) {
    if (i >= args.size() || !args[i].is_integer()) throw std::runtime_error("expected a handle");
    return std::get<int64_t>(args[i].storage());
}
Value file_read(ccamr::State&, Args args, ccamr::Span) { return read_file(str(args,0)); }
Value peg_compile(ccamr::State&, Args args, ccamr::Span) {
    const auto& text = str(args,0);
    mulib_peg_error_t error{};
    Peg peg(mulib_peg_compile(text.data(),text.size(),&error),mulib_peg_destroy);
    if (!peg) throw std::runtime_error("PEG: " + std::string(error.message));
    grammars.push_back(std::move(peg));
    return Value(static_cast<int64_t>(grammars.size()-1));
}
Value peg_parse(ccamr::State&, Args args, ccamr::Span) {
    auto* peg = grammars.at(index(args,0)).get();
    const auto& start = str(args,1);
    const auto& input = str(args,2);
    mulib_parsec_result_t result{};
    std::unique_ptr<mulib_parsec_result_t,decltype(&mulib_parsec_result_free)> guard(&result,mulib_parsec_result_free);
    int status = mulib_peg_run(peg,start.c_str(),input.data(),input.size(),1,nullptr,&result);
    if (status < 0) throw std::runtime_error("PEG evaluator resource or argument error");
    if (!status) return Value("!" + std::to_string(result.error.offset));
    std::ostringstream out;
    for (size_t i=0;i<result.count;++i) {
        const auto& c=result.captures[i];
        out << mulib_peg_rule_name(peg,c.tag) << ' ' << c.offset << ' ' << c.length << ' ' << c.first << '\n';
    }
    return out.str();
}
Value markup_node(ccamr::State&, Args args, ccamr::Span) {
    auto& tag=str(args,0);
    auto& value=str(args,1);
    const auto kind=tag=="#text" ? MULIB_MKIR_TEXT : tag=="#document" ? MULIB_MKIR_DOCUMENT : MULIB_MKIR_ELEMENT;
    size_t id;
    if (!mulib_mkir_tree_add(&tree,MULIB_MKIR_NONE,kind,tag.c_str(),value.data(),value.size(),MULIB_MKIR_NONE,MULIB_MKIR_NONE,&id))
        throw std::runtime_error("markup allocation failed");
    return Value(static_cast<int64_t>(id));
}
Value markup_attach(ccamr::State&, Args args, ccamr::Span) {
    if (!mulib_mkir_tree_attach(&tree,index(args,1),index(args,0))) throw std::runtime_error("invalid markup attachment");
    return {};
}
Value markup_attr(ccamr::State&, Args args, ccamr::Span) {
    if (!mulib_mkir_tree_attr(&tree,index(args,0),str(args,1).c_str(),str(args,2).c_str())) throw std::runtime_error("invalid attribute");
    return {};
}
std::string escape(std::string_view text) {
    std::string out;
    for (char c : text) switch(c) {
        case '&': out+="&amp;"; break;
        case '<': out+="&lt;"; break;
        case '>': out+="&gt;"; break;
        case '"': out+="&quot;"; break;
        default: out+=c;
    }
    return out;
}
void render(std::ostream& out,size_t id) {
    if(id>=tree.count) throw std::runtime_error("invalid document handle");
    const auto& node=tree.nodes[id];
    if(node.kind==MULIB_MKIR_TEXT) { out<<escape({node.value,node.value_length}); return; }
    if(node.kind==MULIB_MKIR_ELEMENT) {
        out<<'<'<<node.name;
        for(size_t i=0;i<tree.attr_count;++i) if(tree.attrs[i].owner==id)
            out<<' '<<tree.attrs[i].key<<"=\""<<escape(tree.attrs[i].value)<<"\"";
        out<<'>';
    }
    for(size_t child=node.first_child;child!=MULIB_MKIR_NONE;child=tree.nodes[child].next) render(out,child);
    if(node.kind==MULIB_MKIR_ELEMENT) out<<"</"<<node.name<<'>';
}
Value markup_html(ccamr::State&, Args args, ccamr::Span) {
    std::ostringstream out;
    render(out,index(args,0));
    mulib_mkir_tree_free(&tree);
    return out.str();
}
std::string quote(std::string_view s) {
    std::string q="\"";
    for(unsigned char c:s) {
        if(c=='"' || c=='\\') { q+='\\'; q+=char(c); }
        else if(c<32 || c==127) { q+='\\'; q+=std::to_string(1000+c).substr(1); }
        else q+=char(c);
    }
    return q+'"';
}
void emit(std::ostream& out,tilly_form_seq forms) {
    out<<'{';
    for(size_t i=0;i<forms.length;++i) {
        const auto& f=forms.items[i]->v.Form;
        out<<"{head="<<quote(f.head)<<",args="<<quote({f.arguments.data,f.arguments.length})
           <<",raw="<<quote({f.payload.data,f.payload.length})<<",offset="<<f.offset<<",kids=";
        emit(out,f.children);
        out<<"},";
    }
    out<<'}';
}
}
int main(int argc,char** argv) {
    bool inspect=argc==3 && std::string_view(argv[1])=="inspect";
    bool check=argc==3 && std::string_view(argv[1])=="check";
    bool daemon=argc==4 && std::string_view(argv[1])=="daemon";
    if(!check && !inspect && !daemon && !(argc>=3 && std::string_view(argv[1])=="run")) {
        std::cerr<<"usage: tilly check PROGRAM | tilly run PROGRAM [PROCEDURE [ARG...]] | tilly daemon PROGRAM LOGFILE\n"; return 2;
    }
    tilly_arena arena;
    tilly_arena_init(&arena);
    std::unique_ptr<tilly_arena,decltype(&tilly_arena_destroy)> owner(&arena,tilly_arena_destroy);
    std::unique_ptr<mulib_mkir_tree_t,decltype(&mulib_mkir_tree_free)> doc(&tree,mulib_mkir_tree_free);
    try {
        auto source=read_file(argv[2]);
        size_t offset=source.find('\0');
        if(offset!=std::string::npos) throw std::runtime_error("NUL in source");
        const auto manifest=extract_manifest(source);
        auto program=offset==std::string::npos ? tilly_parse(source.c_str(),&arena,&offset) : nullptr;
        if(!program) throw std::runtime_error("syntax error at byte "+std::to_string(offset));
        ProgramManifest metadata{};
        if (!manifest.empty()) metadata=validate_manifest(manifest);
        if(daemon && !metadata.daemonizable) throw std::runtime_error("manifest requires daemonizable: true");
        if(!check && !inspect && metadata.sandbox_requested)
            throw std::runtime_error("execution with a declared sandbox requires a sandbox runner");
        ccamr::State state;
        register_system(state);
        daemon_mode=daemon;
        register_web(state,daemon ? argv[3] : nullptr);
        state.register_function("tilly_print", [](ccamr::State&, Args args, ccamr::Span) -> Value {
            auto& out=daemon_mode ? std::cerr : std::cout;
            if (!(out << str(args, 0) << '\n' << std::flush))
                throw std::runtime_error("cannot write output");
            return {};
        });
        state.register_function("file_read",file_read);
        state.register_function("peg_compile",peg_compile);
        state.register_function("peg_parse",peg_parse);
        state.register_function("markup_node",markup_node);
        state.register_function("markup_attach",markup_attach);
        state.register_function("markup_attr",markup_attr);
        state.register_function("markup_html",markup_html);
        std::ostringstream chunk;
        chunk<<libraries<<"\nlocal preludes="<<quote(TILLY_PRELUDES)<<"\nlocal manifest_json="<<quote(metadata.json)<<"\nlocal inspecting="<<(inspect ? "true" : "false")<<"\nlocal forms=";
        emit(chunk,program->forms);
        chunk<<"\nlocal proc="<< (argc<4 || daemon ? "nil" : quote(argv[3])) <<"\nlocal checking="<<(check ? "true" : "false")<<"\nlocal daemonizing="<<(daemon ? "true" : "false")<<"\nlocal inputs={";
        for(int i=4;i<argc;++i) chunk<<quote(argv[i])<<',';
        chunk<<"}\n"<<driver;
        Value result=ccamr::run(state,chunk.str());
        if(check) std::cout<<"OK\n";
        else if(result.as_string()) std::cout<<*result.as_string();
        else throw std::runtime_error("missing output");
        return 0;
    } catch(const std::exception& e) { std::cerr<<argv[2]<<": "<<e.what()<<'\n'; return 1; }
}
