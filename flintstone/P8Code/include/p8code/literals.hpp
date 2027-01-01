#pragma once
#include "model.hpp"
#include <array>
#include <optional>
#include <variant>

namespace p8code {
// Compiler-side bounded byte-regex descriptor. Capture-free Thompson NFA,
// deliberately rejecting extensions not represented by this grammar.
class ByteRegex {
    enum class K {bytes,epsilon,split,begin,end,accept};
    struct Node {K kind;std::array<Word,4> chars{};Id out=none,other=none;};
    using Link=std::pair<Id,bool>;
    struct Fragment {Id entry;std::vector<Link> exits;};
    std::vector<Node> nodes_;
    Id entry_=none;
    class Parser {
        ByteRegex& re_;std::string_view source_;std::size_t pos_=0;
        bool more()const{return pos_<source_.size();}
        char peek()const{return more()?source_[pos_]:0;}
        char get(){require(more(),"unexpected regex end");return source_[pos_++];}
        Id node(K k) {require(re_.nodes_.size()<4096,"regex state limit");
            re_.nodes_.push_back(Node{k,{},none,none});return static_cast<Id>(re_.nodes_.size()-1);}
        void patch(const std::vector<Link>& links,Id target) {
            for(auto [n,second]:links)(second?re_.nodes_[n].other:re_.nodes_[n].out)=target;
        }
        Fragment single(K k){auto id=node(k);return {id,{{id,false}}};}
        static void set(Node& n,unsigned b){n.chars[b/64]|=Word{1}<<(b%64);}
        unsigned literal() {
            auto c=static_cast<unsigned char>(get());
            if(c!='\\')return c;
            auto e=static_cast<unsigned char>(get());
            if(e=='n')return '\n';
            if(e=='r')return '\r';
            if(e=='t')return '\t';
            require(std::string_view("\\.^$[]()|*+?-").find(static_cast<char>(e))!=std::string_view::npos,"unsupported regex escape");
            return e;
        }
        Fragment atom(unsigned depth) {
            require(depth<=64,"regex nesting limit");
            if(peek()=='('){get();require(peek()!='?',"regex extension group unsupported");auto f=alternative(depth+1);require(get()==')',"unclosed regex group");return f;}
            if(peek()=='^'){get();return single(K::begin);}
            if(peek()=='$'){get();return single(K::end);}
            auto f=single(K::bytes);auto& n=re_.nodes_[f.entry];
            if(peek()=='.'){get();n.chars.fill(~Word{0});return f;}
            if(peek()=='['){
                get();bool invert=peek()=='^';if(invert)get();
                require(more()&&peek()!=']',"empty character class");
                while(more()&&peek()!=']') {
                    unsigned lo=literal(),hi=lo;
                    if(peek()=='-'&&pos_+1<source_.size()&&source_[pos_+1]!=']'){
                        get();hi=literal();require(lo<=hi,"reversed character class range");
                    }
                    for(auto b=lo;b<=hi;++b)set(n,b);
                }
                require(get()==']',"unclosed character class");if(invert)for(auto& x:n.chars)x=~x;return f;
            }
            require(more()&&std::string_view(")*+?|{}]").find(peek())==std::string_view::npos,"unexpected regex operator");
            set(n,literal());return f;
        }
        Fragment repeat(unsigned depth) {
            auto f=atom(depth);char q=peek();
            if(q=='*'||q=='+'||q=='?') {
                get();auto j=node(K::split);re_.nodes_[j].out=f.entry;
                if(q=='?'){f.exits.push_back({j,true});f.entry=j;}
                else {patch(f.exits,j);f.exits={{j,true}};if(q=='*')f.entry=j;}
                require(peek()!='*'&&peek()!='+'&&peek()!='?',"repeated quantifier unsupported");
            }
            return f;
        }
        Fragment concat(unsigned depth) {
            if(!more()||peek()==')'||peek()=='|')return single(K::epsilon);
            auto f=repeat(depth);
            while(more()&&peek()!=')'&&peek()!='|') {auto g=repeat(depth);patch(f.exits,g.entry);f.exits=std::move(g.exits);}
            return f;
        }
        Fragment alternative(unsigned depth) {
            auto f=concat(depth);
            while(peek()=='|') {
                get();auto g=concat(depth);auto j=node(K::split);
                re_.nodes_[j].out=f.entry;re_.nodes_[j].other=g.entry;f.entry=j;
                f.exits.insert(f.exits.end(),g.exits.begin(),g.exits.end());
            }
            return f;
        }
    public:
        Parser(ByteRegex& r,std::string_view s):re_(r),source_(s){}
        void parse(){auto f=alternative(0);require(!more(),"unmatched regex delimiter");auto j=node(K::accept);patch(f.exits,j);re_.entry_=f.entry;}
    };
    void closure(Id root,std::size_t pos,std::size_t size,std::vector<Id>& active,
                 std::vector<bool>& seen,std::uint64_t& budget) const {
        std::vector<Id> todo{root};
        while(!todo.empty()){
            require(budget>0,"regex work budget exhausted");--budget;
            auto x=todo.back();todo.pop_back();if(seen[x])continue;seen[x]=true;
            const auto& n=nodes_[x];
            switch(n.kind) {
            case K::epsilon:todo.push_back(n.out);break;
            case K::split:todo.push_back(n.out);todo.push_back(n.other);break;
            case K::begin:if(pos==0)todo.push_back(n.out);break;
            case K::end:if(pos==size)todo.push_back(n.out);break;
            case K::bytes:case K::accept:active.push_back(x);break;
            }
        }
    }
public:
    struct Match {std::size_t begin,end;bool operator==(const Match&)const=default;};
    static ByteRegex compile(std::string_view pattern) {
        require(pattern.size()<=1024,"regex pattern limit");
        ByteRegex re;Parser(re,pattern).parse();return re;
    }
    std::size_t states() const noexcept{return nodes_.size();}
    // Leftmost-longest search in byte coordinates. Work charged globally across
    // all attempted starts, including epsilon transitions and inspections.
    std::optional<Match> find(std::string_view input,std::uint64_t budget=1000000) const {
        require(entry_<nodes_.size()&&input.size()<=1048576,"invalid regex or input size");
        for(std::size_t start=0;start<=input.size();++start) {
            std::vector<Id> active;std::vector<bool> seen(nodes_.size());closure(entry_,start,input.size(),active,seen,budget);
            std::optional<Match> best;
            for(std::size_t pos=start;;++pos) {
                std::vector<Id> next;std::fill(seen.begin(),seen.end(),false);
                for(auto x:active) {
                    require(budget>0,"regex work budget exhausted");--budget;
                    const auto& n=nodes_[x];if(n.kind==K::accept)best=Match{start,pos};
                    if(n.kind==K::bytes&&pos<input.size()) {
                        unsigned b=static_cast<unsigned char>(input[pos]);
                        if(n.chars[b/64]&(Word{1}<<(b%64)))closure(n.out,pos+1,input.size(),next,seen,budget);
                    }
                }
                if(pos==input.size()||next.empty())break;
                active=std::move(next);
            }
            if(best)return best;
        }
        return std::nullopt;
    }
};

struct ArgumentSlot { Id index; };
using CommandPart=std::variant<std::string,ArgumentSlot>;
struct CommandPlan {std::string program;std::vector<std::string> argv;};
struct CommandTemplate {
    std::string program;
    std::vector<CommandPart> arguments;
    Id arity=0;
    CommandPlan bind(const std::vector<std::string>& values) const {
        require(values.size()==arity&&arity<=1024&&arguments.size()<=1024,"command arity/argument limit");
        std::size_t bytes=0;
        auto checked=[&](const std::string& s) {
            require(s.find('\0')==std::string::npos&&s.size()<=65536&&s.size()+1<=1048576-bytes,"invalid or oversized argv data");
            bytes+=s.size()+1;return s;
        };
        require(!program.empty(),"empty program name");
        CommandPlan plan{checked(program),{}};
        for(const auto& part:arguments) {
            if(auto s=std::get_if<std::string>(&part))plan.argv.push_back(checked(*s));
            else plan.argv.push_back(checked(at(values,std::get<ArgumentSlot>(part).index)));
        }
        return plan; // No shell parsing or process execution, even for metacharacters.
    }
};
} // namespace p8code
