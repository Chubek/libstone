#include <MLVM/dialect/registry.hpp>
#include <MLVM/syntax/module.hpp>
#include <MLVM/backend/mull/pipeline.hpp>
#include <MLVM/interp/execute.h>
#include <LibDSL.hpp>
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using mlvm::dialect::Registry;
using mlvm::dialect::OperationSchema;
using mlvm::syntax::Module;
using mlvm::syntax::Operation;
namespace scalar = mlvm::backend::mull;

template<class T> T integer(std::string_view text) {
    T value{};
    auto [end, err] = std::from_chars(text.data(), text.data()+text.size(), value);
    if (err != std::errc{} || end != text.data()+text.size())
        throw std::invalid_argument("invalid integer: " + std::string(text));
    return value;
}
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> parts;
    do {
        auto n=s.find(sep);
        parts.emplace_back(s.substr(0,n));
        if (n==s.npos) break;
        s.remove_prefix(n+1);
    } while (true);
    return parts;
}
bool identifier(std::string_view s, bool qualified=false) {
    if (s.empty()) return false;
    bool first=true, dot=false;
    for (const char c:s) {
        const bool alpha=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';
        if (c=='.') {
            if (first) return false;
            first=true; dot=true;
            continue;
        }
        if (!alpha && (first||c<'0'||c>'9')) return false;
        first=false;
    }
    return !first && (!qualified||dot);
}
std::vector<std::string> names(const std::string& field) {
    if (field=="-") return {};
    auto list=split(field, ',');
    if (list.size()>256||std::ranges::any_of(list,[](const auto& n){return !identifier(n);}))
        throw std::runtime_error("invalid schema type/effect list");
    return list;
}
std::string join(const std::vector<std::string>& values, std::string_view delim) {
    std::string s;
    for (const auto& value:values) { if (!s.empty()) s+=delim; s+=value; }
    return s;
}
std::string read_input() {
    constexpr std::size_t limit=4*1024*1024;
    std::string bytes(limit+1,'\0');
    std::cin.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    if (std::cin.bad() || !std::cin.eof()) throw std::runtime_error("MLVM request size limit");
    bytes.resize(static_cast<std::size_t>(std::cin.gcount()));
    if (bytes.find('\0')!=bytes.npos) throw std::runtime_error("NUL in MLVM request");
    return bytes;
}
void register_integer(Registry& r) {
    mlvm::dialect::DialectSchema d{"neoint", {
        {"neoint.constant", {}, {"i64"}, 0,0,{"pure"}},
        {"neoint.return", {"i64"}, {}, 0,0,{"control"}},
    }};
    for (const std::string n: {"add","sub","mul","sdiv","srem","eq","lt"})
        d.operations.push_back({"neoint."+n, {"i64","i64"},{"i64"},0,0,
            {n=="sdiv" || n=="srem" ? "may_trap" : "pure"}});
    r.add(d);
}
bool same(mlvm_dialect_names a, mlvm_dialect_names b, bool unordered=false) {
    if (a.count != b.count) return false;
    std::vector<std::string> x,y;
    for (std::size_t i=0;i<a.count;++i) { x.emplace_back(a.items[i]); y.emplace_back(b.items[i]); }
    if (unordered) { std::sort(x.begin(),x.end()); std::sort(y.begin(),y.end()); }
    return x==y;
}
struct Request {
    Registry registry;
    std::map<std::string,std::string> aliases;
    std::vector<std::string> dialect_names{"arith","func","neoint"};
    std::string source;
    explicit Request(std::string_view bytes) {
        register_integer(registry);
        scalar::register_scalar_dialects(registry);
        if (!bytes.starts_with("NEOMLVM/1\n")) throw std::runtime_error("invalid NeoTMG MLVM protocol");
        bytes.remove_prefix(10);
        std::map<std::string,mlvm::dialect::DialectSchema> schemas;
        bool end=false;
        while (!bytes.empty()) {
            auto n=bytes.find('\n');
            if (n==bytes.npos) break;
            auto line=bytes.substr(0,n); bytes.remove_prefix(n+1);
            if (line=="MODULE") { end=true; break; }
            auto fields=split(line,'\t');
            if (fields.size()==2 && fields[0]=="D") {
                if (!identifier(fields[1])||fields[1].find('.')!=std::string::npos) throw std::runtime_error("invalid dialect namespace");
                if (!schemas.emplace(fields[1],mlvm::dialect::DialectSchema{fields[1],{}}).second)
                    throw std::runtime_error("duplicate dialect");
            } else if (fields.size()==9 && fields[0]=="O") {
                auto i=schemas.find(fields[1]);
                if (i==schemas.end()) throw std::runtime_error("operation without dialect");
                if (!identifier(fields[2],true)||!fields[2].starts_with(fields[1]+".")||
                    (fields[8]!="-"&&!identifier(fields[8],true))) throw std::runtime_error("invalid qualified operation");
                if (i->second.operations.size()>=256) throw std::runtime_error("too many dialect operations");
                i->second.operations.push_back({fields[2],names(fields[3]),names(fields[4]),
                        integer<std::size_t>(fields[5]),integer<std::size_t>(fields[6]),names(fields[7])});
                if (fields[8]!="-") {
                    if (!aliases.emplace(fields[2],fields[8]).second)
                        throw std::runtime_error("duplicate lowering");
                }
            } else throw std::runtime_error("invalid dialect declaration");
            if (schemas.size()>64) throw std::runtime_error("too many dialects");
        }
        if (!end) throw std::runtime_error("missing module marker");
        for (auto& [n,d]:schemas) { registry.add(d); dialect_names.push_back(n); }
        // Alias lowering is deliberately conservative: precisely matching operation
        // shape and explicit effects. Schema equality does not prove semantic
        // equivalence; alias authors are trusted to provide a correct definition.
        for (const auto& [from,to]:aliases) {
            const auto* a=registry.find(from); const auto* b=registry.find(to);
            if (!a || !b || a->regions!=b->regions || a->successors!=b->successors ||
                !same(a->operands,b->operands) || !same(a->results,b->results) ||
                !same(a->effects,b->effects,true))
                throw std::runtime_error("incompatible dialect lowering: "+from+" -> "+to);
            (void)destination(from);
        }
        source=bytes;
    }
    std::string destination(std::string op) const {
        for (std::size_t i=0;i<=aliases.size();++i) {
            auto it=aliases.find(op);
            if (it==aliases.end()) return op;
            op=it->second;
        }
        throw std::runtime_error("dialect lowering cycle");
    }
};
std::string json_names(mlvm_dialect_names list) {
    std::string s="[";
    for (std::size_t i=0;i<list.count;++i) {
        if (i) s+=',';
        s+="\""+std::string(list.items[i])+"\"";
    }
    return s+"]";
}
std::string describe(const Request& req) {
    std::string s="{\"format\":\"NeoTMG/MLVM-dialects/1\",\"dialects\":[";
    bool dialect_comma=false;
    for (const auto& name:req.dialect_names) {
        const auto* d=req.registry.find_dialect(name);
        if (!d) throw std::runtime_error("missing registered dialect");
        if (dialect_comma) s+=',';
        dialect_comma=true;
        s+="{\"namespace\":\""+name+"\",\"operations\":[";
        for (std::size_t i=0;i<d->operation_count;++i) {
            if (i) s+=',';
            const auto& op=d->operations[i];
            s+="{\"name\":\""+std::string(op.name)+"\",\"operands\":"+json_names(op.operands)+
                ",\"results\":"+json_names(op.results)+",\"effects\":"+json_names(op.effects)+
                ",\"regions\":"+std::to_string(op.regions)+",\"successors\":"+std::to_string(op.successors);
            if (const auto alias=req.aliases.find(op.name);alias!=req.aliases.end())
                s+=",\"lower_to\":\""+alias->second+"\"";
            s+='}';
        }
        s+="]}";
    }
    return s+"]}\n";
}
std::string render(const Module& m) {
    std::string out="module {\n";
    for (const auto& op:m.operations) {
        out+="  ";
        if (!op.results.empty()) out+=join(op.results,", ")+" = ";
        out+=op.name+"("+join(op.operands,", ")+")";
        if (!op.literals.empty()) out+=" ["+join(op.literals,", ")+"]";
        out+=" : ("+join(op.operand_types,", ")+") -> ("+join(op.result_types,", ")+");\n";
    }
    return out+"}\n";
}
Module lower(const Request& req, Module m) {
    for (auto& op:m.operations) op.name=req.destination(op.name);
    return mlvm::syntax::parse(render(m),*req.registry.native_handle());
}
void verify_literals(const Module& m) {
    for (const auto& op:m.operations) {
        try {
            if (op.name=="neoint.constant") {
                if (op.literals.size()!=1) throw std::runtime_error("expected one i64 literal");
                (void)integer<std::int64_t>(op.literals[0]);
            } else if (op.name=="arith.constant") {
                if (op.literals.size()!=1) throw std::runtime_error("expected one f64 literal");
                const auto& text=op.literals[0]; double x{};
                auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),x);
                if (error!=std::errc{}||end!=text.data()+text.size()||!std::isfinite(x))
                    throw std::runtime_error("expected finite f64");
            } else if (op.name=="arith.constant_bool") {
                if (op.literals.size()!=1||(op.literals[0]!="true"&&op.literals[0]!="false"))
                    throw std::runtime_error("expected bool literal");
            } else if ((op.name.starts_with("arith.")||op.name.starts_with("neoint.")||op.name.starts_with("func."))&&
                       !op.literals.empty()) throw std::runtime_error("unexpected literal");
            if ((op.name=="neoint.return"||op.name=="func.return"||op.name=="func.return_bool")&&
                &op!=&m.operations.back()) throw std::runtime_error("return must be final");
        } catch (const std::exception& e) { throw mlvm::syntax::ParseError(op.offset,op.name+": "+e.what()); }
    }
}
std::string export_ssa(const Module& m) {
    std::map<std::string,std::string> ids;
    std::string out="{\"ops\":[";
    bool comma=false;
    for (const auto& op:m.operations) {
        if (op.name=="neoint.return") {
            if (&op!=&m.operations.back()) throw std::runtime_error("return must be final");
            return out+"],\"result\":\""+ids.at(op.operands.at(0))+"\"}\n";
        }
        if (!op.name.starts_with("neoint.")) throw std::runtime_error("integer SSA export does not support "+op.name);
        auto id="%"+std::to_string(ids.size());
        if (comma) out+=',';
        comma=true;
        auto name=op.name.substr(7);
        if (name=="lt") name="slt";
        out+="{\"id\":\""+id+"\",\"op\":\""+(name=="constant"?"const":name)+"\"";
        if (name=="constant") out+=",\"value\":\""+op.literals.at(0)+"\"";
        else out+=",\"args\":[\""+ids.at(op.operands.at(0))+"\",\""+ids.at(op.operands.at(1))+"\"]";
        out+='}';
        ids.emplace(op.results.at(0),id);
    }
    throw std::runtime_error("missing neoint.return");
}
std::int64_t int_eval(const Module& m) {
    std::map<std::string,std::int64_t> values;
    if (m.operations.size()>4096) throw std::runtime_error("integer operation limit");
    for (const auto& op:m.operations) {
        try {
            if (op.name=="neoint.return") {
                if (&op!=&m.operations.back() || !op.literals.empty())
                    throw std::runtime_error("expected final return without literals");
                return values.at(op.operands.at(0));
            }
            if (!std::string_view(op.name).starts_with("neoint."))
                throw std::runtime_error("no integer executor for operation");
            std::int64_t result{};
            if (op.name=="neoint.constant") {
                if (op.literals.size()!=1) throw std::runtime_error("expected one i64 literal");
                result=integer<std::int64_t>(op.literals.front());
            } else {
                if (!op.literals.empty()) throw std::runtime_error("unexpected literal");
                const auto a=values.at(op.operands.at(0)), b=values.at(op.operands.at(1));
                auto opcode=op.name.substr(7);
                if (opcode=="sdiv") opcode="div";
                if (opcode=="srem") opcode="mod";
                const char* error=nullptr;
                long long checked{};
                // Use MLVM's native interpreter arithmetic. NeoTMG's wrapping
                // add/sub/mul explicitly handle the overflow edge of that API.
                if (mlvm_interp_binary(opcode.c_str(),a,b,&checked,&error)) result=checked;
                else if (opcode=="add" || opcode=="sub" || opcode=="mul") {
                    const auto x=static_cast<std::uint64_t>(a),y=static_cast<std::uint64_t>(b);
                    const auto bits=opcode=="add"?x+y:opcode=="sub"?x-y:x*y;
                    result=std::bit_cast<std::int64_t>(bits);
                } else throw std::runtime_error(error ? error : "MLVM arithmetic failure");
            }
            values.emplace(op.results.at(0),result);
        } catch (const std::exception& e) {
            throw mlvm::syntax::ParseError(op.offset,op.name+": "+e.what());
        }
    }
    throw std::runtime_error("missing neoint.return");
}
bool integer_module(const Module& m) {
    return !m.operations.empty() && std::string_view(m.operations.back().name).starts_with("neoint.");
}
}
int main(int argc,char** argv) {
    try {
        if (argc<2 || argc>4) throw std::runtime_error("usage: neo-mlvm schema|verify|lower|run|ssa-export|mull|graph|mu3ac|assembly [isa-path rules-path]");
        const std::string mode=argv[1];
        Request req(read_input());
        if (mode=="schema") { std::cout<<describe(req); return std::cout?0:1; }
        // req owns registry + text for the entire call.
        auto m=mlvm::syntax::parse(req.source,*req.registry.native_handle());
        if (m.operations.size()>4096) throw std::runtime_error("MLVM operation limit");
        verify_literals(m);
        if (mode=="verify") { if (!req.aliases.empty()) verify_literals(lower(req,m)); std::cout<<render(m); }
        else {
            m=lower(req,std::move(m));
            verify_literals(m);
            if (mode=="ssa-export") std::cout<<export_ssa(m);
            else if (mode=="lower") std::cout<<render(m);
            else if (mode=="run" && integer_module(m)) std::cout<<int_eval(m)<<'\n';
            else {
                const auto src=scalar::lower_typed_scalar_to_mull(m);
                if (mode=="mull") std::cout<<src;
                else if (mode=="run") {
                    mull::Runtime vm(std::vector<std::filesystem::path>{});
                    auto value=vm.run(src,"NeoTMG MLVM");
                    if (value.type()=="number")
                        std::cout<<std::setprecision(std::numeric_limits<double>::max_digits10)<<value.number()<<'\n';
                    else if (value.type()=="bool") std::cout<<(value.truth()?"true":"false")<<'\n';
                    else throw std::runtime_error("unexpected scalar result");
                } else {
                    auto stage=scalar::Stage::graph;
                    scalar::Options opts;
                    // Preserve source order/observable traps; no default rewriting.
                    opts.optimize=false;
                    if (mode=="mu3ac") stage=scalar::Stage::mu3ac;
                    else if (mode=="assembly") {
                        if (argc!=4) throw std::runtime_error("assembly requires ISA and rule paths");
                        stage=scalar::Stage::assembly;
                        opts.isa_directory=argv[2]; opts.selection_rules=argv[3];
                        opts.print_result=true;
                    } else if (mode!="graph") throw std::runtime_error("unknown MLVM mode");
                    std::cout<<scalar::compile(src,stage,opts);
                }
            }
        }
        return std::cout ? 0 : 1;
    } catch (const mlvm::syntax::ParseError& e) {
        std::cerr<<"NeoTMG MLVM byte "<<e.offset()<<": "<<e.what()<<'\n'; return 2;
    } catch (const std::exception& e) {
        std::cerr<<"NeoTMG MLVM: "<<e.what()<<'\n'; return 2;
    }
}
