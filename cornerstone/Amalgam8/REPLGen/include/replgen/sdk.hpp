#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <map>

namespace replgen {
inline constexpr unsigned sdk_version = 1;
inline constexpr std::size_t max_input = 65536, max_output = 65536;
struct Range {
    std::size_t begin{}, end{};
    bool valid(std::size_t size) const noexcept { return begin <= end && end <= size; }
    bool contains(std::size_t p) const noexcept { return begin <= p && p < end; }
    std::size_t size() const noexcept { return end - begin; }
    bool operator==(const Range&) const = default;
};
inline bool boundary(std::string_view s, std::size_t p) {
    return p <= s.size() && (p == s.size() || (static_cast<unsigned char>(s[p]) & 0xC0) != 0x80);
}
inline bool valid_range(std::string_view s, Range r) {
    return r.valid(s.size()) && boundary(s,r.begin) && boundary(s,r.end);
}
enum class ParseState { complete, incomplete, invalid };
enum class Role { keyword, literal, comment, name, punctuation, error };
struct Highlight { Range range; Role role; };
struct Pair { Range open, close; };
struct Node { Range range; std::string kind; };
struct Analysis {
    ParseState state{ParseState::invalid};
    std::string diagnostic;
    std::vector<Highlight> highlights;
    std::vector<Pair> pairs;
    // Real parser-derived spans; never invent blocks from indentation.
    std::vector<Node> nodes;
    unsigned indent{};
};
struct Candidate { Range replace; std::string text, label; double score{}; };
struct Result { bool ok{}; std::string text; };
using Sink = std::function<void(std::string_view)>;
struct Execution {
    Sink write;
    const std::atomic_bool& cancelled;
};
class Language {
public:
    virtual ~Language() = default;
    // Both queries must be observational, never evaluate user code.
    virtual Analysis analyze(std::string_view source) = 0;
    virtual std::vector<Candidate> complete(std::string_view, std::size_t) { return {}; }
    virtual Result evaluate(std::string_view source, const Execution& execution) = 0;
    // Opt-in: host may call evaluate on a worker; no concurrent calls
    // to this instance. Cancellation must be cooperative and bounded.
    virtual bool background_safe() const noexcept { return false; }
    virtual Result inspect() { return {false,"No value inspector supplied"}; }
    // Optional adapter debugger: implementations may define breakpoint, step,
    // continue, stack and variable operations. core never pretends that an
    // evaluator without a debugger can perform them.
    virtual Result debug(std::string_view) { return {false,"No debugger supplied by this adapter"}; }
};
using Factory = std::function<std::unique_ptr<Language>()>;
struct Settings {
    std::string prompt{"repl> "}, continuation{"... "};
    bool vi{}, mouse{true}, suggestions{true}, history{true}, highlight{true};
    unsigned indent{2};
    // A language may reserve @ for its own syntax (Ruby instance variables).
    // Host-selected punctuation-only prefix; never saved in history preferences.
    std::string directive_prefix{"@"};
};
inline bool valid_directive_prefix(std::string_view prefix) {
    return !prefix.empty()&&prefix.size()<=8&&std::all_of(prefix.begin(),prefix.end(),[](unsigned char c){
        return c>=33&&c<=126&&!(c>='a'&&c<='z')&&!(c>='A'&&c<='Z')&&!(c>='0'&&c<='9')&&c!='_';
    });
}
struct DirectiveContext {
    Language& language;
    Settings& settings;
    Sink write;
    const std::atomic_bool& cancelled;
};
using Directive = std::function<Result(DirectiveContext&,std::string_view)>;
class Registry;
using ScriptLoader = std::function<void(Registry&,std::string,std::string)>;
using Completion = std::function<std::vector<Candidate>(std::string_view,std::size_t)>;
class Registry {
    std::map<std::string, Directive, std::less<>> directives_;
    std::vector<Completion> completions_;
    std::map<std::string,ScriptLoader,std::less<>> script_loaders_;
public:
    void directive(std::string name, Directive handler) {
        static constexpr std::string_view reserved[]={"help","tab","close","split","next","clear","find","follow","history","forget","config","inspect","debug","quit"};
        if (std::find(std::begin(reserved),std::end(reserved),name)!=std::end(reserved) ||
            name.empty() || name.size()>48 || !handler ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos ||
            !directives_.emplace(std::move(name),std::move(handler)).second)
            throw std::invalid_argument("invalid or duplicate directive");
    }
    void script_engine(std::string name,ScriptLoader loader) {
        if(name.empty()||!loader||!script_loaders_.emplace(std::move(name),std::move(loader)).second)
            throw std::invalid_argument("invalid or duplicate script engine");
    }
    void script(std::string_view engine,std::string name,std::string source) {
        auto at=script_loaders_.find(engine);
        if(at==script_loaders_.end())throw std::invalid_argument("script engine not installed: "+std::string(engine));
        if(source.size()>max_input)throw std::invalid_argument("directive source exceeds limit");
        auto copy=*this;
        at->second(copy,std::move(name),std::move(source));
        *this=std::move(copy);
    }
    void completer(Completion handler) {
        if (!handler) throw std::invalid_argument("empty completion provider");
        completions_.push_back(std::move(handler));
    }
    Result dispatch(DirectiveContext& ctx, std::string_view line) const {
        auto sep=line.find_first_of(" \t");
        auto name=line.substr(0,sep);
        auto args=sep==line.npos?std::string_view{}:line.substr(sep+1);
        auto at=directives_.find(name);
        if(at==directives_.end()) return {false,"Unknown directive: "+std::string(name)};
        try { return at->second(ctx,args); }
        catch(const std::exception& e){ return {false,e.what()}; }
    }
    std::vector<std::string> names() const {
        std::vector<std::string> out;
        for(auto& [name,handler]:directives_) out.push_back(name);
        return out;
    }
    std::vector<Candidate> complete(std::string_view s,std::size_t p) const {
        std::vector<Candidate> out;
        for(auto& f:completions_){
            auto v=f(s,p);
            for(auto& c:v) if(out.size()<256) out.push_back(std::move(c));
        }
        return out;
    }
};
// Native extensions are explicitly registered by the embedding application.
// Registry publication is transactional: a throwing plugin leaves it unchanged.
struct Plugin {
    unsigned abi{sdk_version};
    std::string name;
    std::function<void(Registry&)> install;
};
inline void install(Registry& registry,const Plugin& plugin) {
    if(plugin.abi!=sdk_version || plugin.name.empty() || !plugin.install)
        throw std::invalid_argument("incompatible REPLGen extension");
    auto candidate=registry;
    plugin.install(candidate);
    registry=std::move(candidate);
}
inline Analysis checked_analysis(Language& lang,std::string_view s) {
    auto a=lang.analyze(s);
    auto invalid=[&](auto r){return !valid_range(s,r) || !r.size();};
    std::erase_if(a.nodes,[&](auto& n){return invalid(n.range);});
    std::erase_if(a.highlights,[&](auto& h){return invalid(h.range);});
    std::erase_if(a.pairs,[&](auto& p){return invalid(p.open)||invalid(p.close)||p.open.end>p.close.begin;});
    a.indent=std::min(a.indent,64u);
    return a;
}
inline std::optional<Pair> matching_pair(const Analysis& a,std::size_t at) {
    for(auto p:a.pairs) if(p.open.contains(at)||p.close.contains(at)) return p;
    for(auto p:a.pairs) if(p.open.end==at||p.close.end==at) return p;
    return {};
}
inline std::vector<Node> ancestors(const Analysis& a,Range r) {
    std::vector<Node> out;
    for(auto& n:a.nodes) if(n.range.begin<=r.begin&&n.range.end>=r.end &&
        (r.size()||n.range.contains(r.begin)||n.range.end==r.begin)) out.push_back(n);
    std::stable_sort(out.begin(),out.end(),[](auto& l,auto& r){return l.range.size()<r.range.size();});
    out.erase(std::unique(out.begin(),out.end(),[](auto& l,auto& r){return l.range==r.range;}),out.end());
    return out;
}
inline std::vector<Candidate> rank(std::string_view source,std::vector<Candidate> in) {
    std::erase_if(in,[&](auto& c){return !std::isfinite(c.score)||!valid_range(source,c.replace)||c.text.size()>max_input||
        c.text.find('\0')!=std::string::npos||source.size()-c.replace.size()+c.text.size()>max_input;});
    std::stable_sort(in.begin(),in.end(),[](auto& a,auto& b){return a.score>b.score;});
    std::vector<Candidate> out;
    for(auto& c:in) {
        if(std::none_of(out.begin(),out.end(),[&](auto& d){return c.replace==d.replace&&c.text==d.text;}))
            out.push_back(std::move(c));
        if(out.size()==64) break;
    }
    return out;
}
}
