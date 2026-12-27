#include "libdiag/DiagnosticEngine.hpp"
#include "libdiag/JsonRenderer.hpp"
#include "librepair/TypoRepair.hpp"

#include <charconv>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fd = firestone::diag;
namespace fr = firestone::repair;
namespace fi = firestone::ir;

static constexpr std::size_t max_snapshot=8*1024*1024;
static constexpr std::size_t max_wire=32*1024*1024;
static constexpr std::size_t max_reports=1000;
static constexpr std::size_t max_names=4096;

static std::string hex(std::string_view x) {
    if (x.size()%2) throw std::runtime_error("odd hex field");
    auto digit=[](char c)->unsigned {
        if (c>='0'&&c<='9') return unsigned(c-'0');
        if (c>='a'&&c<='f') return unsigned(c-'a'+10);
        throw std::runtime_error("invalid hex field");
    };
    std::string out; out.reserve(x.size()/2);
    for (std::size_t i=0;i<x.size();i+=2)
        out+=static_cast<char>((digit(x[i])<<4)|digit(x[i+1]));
    return out;
}
static std::size_t number(std::string_view x) {
    std::size_t n=0; auto r=std::from_chars(x.data(),x.data()+x.size(),n);
    if (r.ec!=std::errc{}||r.ptr!=x.data()+x.size()) throw std::runtime_error("invalid number");
    return n;
}
static std::vector<std::string_view> fields(const std::string& line) {
    std::vector<std::string_view> out;
    std::string_view remaining=line;
    for (;;) {
        auto sep=remaining.find('\t');
        out.push_back(remaining.substr(0,sep));
        if (sep==std::string_view::npos) break;
        remaining.remove_prefix(sep+1);
    }
    return out;
}
static std::string line(std::istream& in) {
    std::string text;
    if (!std::getline(in,text)) throw std::runtime_error("truncated diagnostic packet");
    return text;
}
static fd::Severity severity(std::string_view s) {
    if (s=="error") return fd::Severity::Error;
    if (s=="warning") return fd::Severity::Warning;
    if (s=="info") return fd::Severity::Info;
    if (s=="note") return fd::Severity::Note;
    throw std::runtime_error("invalid diagnostic severity");
}
static fi::Type signature(std::string_view arity) {
    auto t=fi::Type::function();
    // Model grammar signatures as named function types, so LibSema's exact
    // conversion rule lets LibRepair enforce static parser arity.
    t.name=arity=="-" ? "tmg.rule/dynamic" : "tmg.rule/"+std::to_string(number(arity));
    return t;
}
static bool identifier(std::string_view s) {
    auto letter=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if (s.empty()||!letter(s.front())) return false;
    for(char c:s) if(!letter(c)&&!(c>='0'&&c<='9')) return false;
    return true;
}
int main(int argc,char** argv) {
    try {
        bool json=argc==1||((argc==2)&&std::string_view(argv[1])=="json");
        if(argc>2||(!json&&std::string_view(argv[1])!="text"))
            throw std::runtime_error("usage: neo-diagnostics [json|text]");
        std::string wire(max_wire+1,'\0');
        std::cin.read(wire.data(),static_cast<std::streamsize>(wire.size()));
        if(std::cin.bad()||!std::cin.eof()) throw std::runtime_error("diagnostic packet limit");
        wire.resize(static_cast<std::size_t>(std::cin.gcount()));
        std::istringstream input(std::move(wire));
        if(line(input)!="NTMG-DIAG/1") throw std::runtime_error("unknown diagnostic packet");
        auto path=hex(line(input));
        auto source=hex(line(input));
        if(path.empty()||source.size()>max_snapshot) throw std::runtime_error("source snapshot limit");
        fd::SourceManager sources; sources.add(path,std::move(source));
        auto name_count=number(line(input));
        if(name_count>max_names) throw std::runtime_error("rule candidate limit");
        std::vector<fr::VisibleName> names;
        names.reserve(name_count);
        for(std::size_t n=0;n<name_count;++n) {
            auto record=line(input); auto f=fields(record);
            if(f.size()!=2) throw std::runtime_error("invalid rule entry");
            auto name=hex(f[0]); if(!identifier(name)) throw std::runtime_error("invalid rule name");
            names.push_back({std::move(name),signature(f[1]),0});
        }
        auto count=number(line(input));
        if(count>max_reports) throw std::runtime_error("diagnostic report limit");
        fd::DiagnosticEngine engine;
        engine.set_policy(fd::DiagnosticPolicy{});
        for(std::size_t n=0;n<count;++n) {
            auto record=line(input); auto f=fields(record);
            if(f.size()!=8) throw std::runtime_error("invalid diagnostic entry");
            auto code=hex(f[1]), message=hex(f[2]), rule=hex(f[5]), spelling=hex(f[6]);
            fd::SourceSpan span{path,number(f[3]),number(f[4])};
            if(!sources.valid(span)) throw std::runtime_error("invalid diagnostic source span");
            fd::Diagnostic diag(std::move(code),severity(f[0]),std::move(message),span);
            if(!rule.empty()) diag.origin({"tmg.link",fd::info("parsing rule "+rule,span)});
            if(diag.code=="undefined-rule"&&identifier(spelling)&&sources.slice(span)==spelling) {
                fr::TypoOptions options;
                options.maximum_distance=2; options.allow_widening=false;
                if(f[7]!="-") options.expected_type=signature(f[7]);
                fr::SearchLimits limits;
                limits.maximum_results=5; limits.maximum_states=max_names;
                limits.maximum_work=100000; limits.maximum_cost=2;
                auto report=fr::repair_typo(sources,span,names,options,limits);
                std::vector<fd::FixIt> fixes;
                for(auto& c:report.results) {
                    // LibRepair returns MaybeIncorrect suggestions. Preview
                    // against the same immutable revision; never apply.
                    if(fd::preview_fix(sources,c.proposal)) fixes.push_back(std::move(c.proposal));
                }
                if(!fixes.empty()) {
                    diag.suggest(fd::suggest("nearby grammar names; review the intended rule before applying",std::move(fixes)));
                    diag.info(fd::info("spelling and available static arity checked, grammar semantics not established"));
                }
                if(report.status==fr::SearchStatus::Limit)
                    diag.info(fd::info("rule-name search reached its configured resource budget"));
            }
            engine.emit(std::move(diag));
        }
        if(input.peek()!=std::char_traits<char>::eof()) throw std::runtime_error("trailing diagnostic packet data");
        if(json) std::cout << '[';
        bool first=true;
        for(const auto& diag:engine.diagnostics()) {
            if(json) {
                if(!first) std::cout << ',';
                std::cout << fd::render_json(diag,sources);
            } else std::cout << fd::render_text(diag,sources);
            first=false;
        }
        if(json) std::cout << "]\n";
        return std::cout?0:1;
    } catch(const std::exception& e) {
        std::cerr << "neo-diagnostics: " << e.what() << '\n';
        return 2;
    }
}
