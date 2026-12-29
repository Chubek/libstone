#include <quoinstone/math.hpp>
#include <stdexcept>
namespace quoinstone::document {
namespace q=postscript::math;
namespace {
class LocatedMathError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
[[noreturn]] void fail(const DocumentNode& n,const std::string& message){
    if(n.span.file.empty() && n.span.begin==0 && n.span.end==0) throw LocatedMathError(message);
    throw LocatedMathError(message+" ("+(n.span.file.empty()?"<input>":n.span.file)+":"+
                           std::to_string(n.span.begin)+"-"+std::to_string(n.span.end)+")");
}
void check_tree(const DocumentNode& root){
    std::vector<std::pair<const DocumentNode*,size_t>> pending{{&root,0}};
    size_t count=0,bytes=0;
    while(!pending.empty()){
        auto [n,depth]=pending.back();pending.pop_back();
        if(depth>128||++count>65536)fail(*n,"math document tree limit");
        if(n->text.size()>1024*1024 || bytes>1024*1024-n->text.size())fail(*n,"math document text limit");
        bytes+=n->text.size();
        for(auto& child:n->children)pending.emplace_back(&child,depth+1);
    }
}
q::Node row(const std::vector<DocumentNode>&,size_t depth=0);
q::Node atom(q::Kind k,std::string s){return {k,std::move(s),{}};}
q::Node make(q::Kind k,std::vector<q::Node> children){return {k,{},std::move(children)};}
void chars(std::vector<q::Node>& out,std::string_view text){
    for(size_t i=0;i<text.size();){
        unsigned char c=text[i];size_t len=c<128?1:c<224?2:c<240?3:4;if(len>text.size()-i)throw std::runtime_error("invalid math text");
        auto s=std::string(text.substr(i,len));i+=len;
        if(c==' '||c=='\t'||c=='\n'||c=='\r')continue;
        bool digit=c>='0'&&c<='9';
        bool letter=(c>='a'&&c<='z')||(c>='A'&&c<='Z');
        bool op=(c<128&&!letter&&!digit)||s=="×"||s=="·"||s=="≤"||s=="≥"||s=="≠"||s=="±"||s=="→"||s=="∑"||s=="∫"||s=="∞"||s=="…"||s=="−";
        auto value=atom(digit?q::Kind::number:op?q::Kind::oper:q::Kind::identifier,std::move(s));
        q::validate(value);
        out.push_back(std::move(value));
    }
}
q::Node node(const DocumentNode& n,size_t depth){
    try {
    if(depth>128)throw std::runtime_error("math nesting limit");
    if(n.kind=="group")return row(n.children,depth+1);
    if(n.kind=="text"){if(!n.children.empty())throw std::runtime_error("math text has children");std::vector<q::Node> a;chars(a,n.text);return a.size()==1?std::move(a[0]):make(q::Kind::row,std::move(a));}
    if(n.kind=="mathtext"){if(n.children.size()!=1)throw std::runtime_error("math text requires one argument");auto value=atom(q::Kind::text,plain_text(n));q::validate(value);return value;}
    if(n.kind=="math-space"){if(n.children.size()!=1)fail(n,"invalid math spacing");return atom(q::Kind::space,plain_text(n.children[0]));}
    if(n.kind=="math-style"||n.kind=="math-class"){
        if(n.children.size()!=2)throw std::runtime_error("invalid math modifier arity");
        return {n.kind=="math-style"?q::Kind::style:q::Kind::atom_class,plain_text(n.children[0]),{node(n.children[1],depth+1)}};
    }
    if(n.kind=="math-choice"){
        if(n.children.size()!=4)throw std::runtime_error("mathchoice needs four branches");
        std::vector<q::Node> options;for(auto& c:n.children)options.push_back(node(c,depth+1));
        return make(q::Kind::choice,std::move(options));
    }
    if(n.kind=="math-large"||n.kind=="math-name"){
        if(n.children.size()!=1)throw std::runtime_error("invalid operator arity");
        auto text=plain_text(n.children[0]);
        if(n.kind=="math-large")return atom(q::Kind::large_operator,text);
        auto op=q::Node{q::Kind::atom_class,"op",{atom(q::Kind::text,text)}};
        bool under=text=="lim"||text=="limsup"||text=="liminf"||text=="max"||text=="min"||text=="sup"||text=="inf";
        return {q::Kind::limits,under?"displaylimits":"nolimits",{std::move(op)}};
    }
    if(n.kind=="frac"||n.kind=="sqrt"||n.kind=="root"){if(n.children.size()!=(n.kind=="sqrt"?1u:2u))throw std::runtime_error("invalid math command arity");std::vector<q::Node> a;for(auto& c:n.children)a.push_back(node(c,depth+1));return make(n.kind=="frac"?q::Kind::fraction:n.kind=="root"?q::Kind::root:q::Kind::radical,std::move(a));}
    throw std::runtime_error("unsupported math node: "+n.kind);
    }catch(const LocatedMathError&){throw;}catch(const std::runtime_error& e){fail(n,e.what());}
}
q::Node row(const std::vector<DocumentNode>& children,size_t level){
    if(level>128)throw std::runtime_error("math nesting limit");
    size_t fence_depth=0;
    for(size_t i=0;i<children.size();++i){if(children[i].kind=="left-fence"){++fence_depth;continue;}if(children[i].kind=="right-fence"){if(!fence_depth)throw std::runtime_error("unmatched right delimiter");--fence_depth;continue;}if(fence_depth||(children[i].kind!="over"&&children[i].kind!="atop"))continue;
        std::vector<DocumentNode> a(children.begin(),children.begin()+i),b(children.begin()+i+1,children.end());
        size_t depth=0;for(auto& c:b){if(c.kind=="left-fence")++depth;else if(c.kind=="right-fence"&&depth)--depth;else if(!depth&&(c.kind=="over"||c.kind=="atop"))throw std::runtime_error("ambiguous generalized fraction");}
        return make(children[i].kind=="over"?q::Kind::fraction:q::Kind::stack,{row(a,level+1),row(b,level+1)});
    }
    std::vector<q::Node> out;
    for(size_t i=0;i<children.size();++i){auto& n=children[i];
        if(n.kind=="left-fence"){
            size_t j=i+1,depth=1;for(;j<children.size();++j){if(children[j].kind=="left-fence")++depth;else if(children[j].kind=="right-fence"&&!--depth)break;}
            if(j==children.size())throw std::runtime_error("unmatched left delimiter");
            auto delim=[](const DocumentNode& d){
                if(d.children.size()!=1||d.children[0].kind!="text"||!d.children[0].children.empty())fail(d,"invalid math delimiter");
                auto s=d.children[0].text;
                if(s!="."&&s!="("&&s!=")"&&s!="["&&s!="]"&&s!="{"&&s!="}"&&s!="|"&&s!="‖"&&s!="<"&&s!=">"&&s!="⟨"&&s!="⟩")fail(d,"unsupported math delimiter");
                return s=="."?make(q::Kind::row,{}):atom(q::Kind::oper,s);
            };
            std::vector<DocumentNode> inside(children.begin()+i+1,children.begin()+j);
            out.push_back(make(q::Kind::fenced,{delim(n),row(inside,level+1),delim(children[j])}));i=j;continue;
        }
        if(n.kind=="math-style-decl"){
            if(n.children.size()!=1)fail(n,"invalid math style");
            out.push_back({q::Kind::style_switch,plain_text(n.children[0]),{}});continue;
        }
        if(n.kind=="math-limits"){
            if(out.empty()||n.children.size()!=1)fail(n,"limits require a preceding operator");
            auto* base=&out.back();
            if(base->kind==q::Kind::sub||base->kind==q::Kind::sup||base->kind==q::Kind::subsup)base=&base->children[0];
            if(q::atom_class(*base)!=q::AtomClass::op)fail(n,"limits require operator atom");
            auto old=std::move(*base);
            if(old.kind==q::Kind::limits){auto inner=std::move(old.children[0]);old=std::move(inner);}
            *base={q::Kind::limits,plain_text(n.children[0]),{std::move(old)}};continue;
        }
        if(n.kind=="text"){if(!n.children.empty())fail(n,"math text has children");try{chars(out,n.text);}catch(const std::runtime_error& e){fail(n,e.what());}continue;}
        if(n.kind=="sup"||n.kind=="sub"){
            if(out.empty()||out.back().kind==q::Kind::style_switch||out.back().kind==q::Kind::space||n.children.size()!=1)fail(n,"script requires a base and one argument");
            auto base=std::move(out.back());out.pop_back();auto arg=node(n.children[0],level+1);
            bool sub=n.kind=="sub";
            if(base.kind==q::Kind::subsup||(sub&&base.kind==q::Kind::sub)||(!sub&&base.kind==q::Kind::sup))fail(n,"duplicate math script");
            if(sub&&base.kind==q::Kind::sup){auto exponent=std::move(base.children[1]);out.push_back(make(q::Kind::subsup,{std::move(base.children[0]),std::move(arg),std::move(exponent)}));}
            else if(!sub&&base.kind==q::Kind::sub){base.kind=q::Kind::subsup;base.children.push_back(std::move(arg));out.push_back(std::move(base));}
            else out.push_back(make(sub?q::Kind::sub:q::Kind::sup,{std::move(base),std::move(arg)}));
        }else out.push_back(node(n,level+1));
    }
    return make(q::Kind::row,std::move(out));
}
}
q::Formula math_formula(const DocumentNode& n){try{if(n.kind!="math"&&n.kind!="displaymath")throw std::runtime_error("math formula node expected");check_tree(n);q::Formula f{row(n.children),n.kind=="displaymath"};q::validate(f.root);return f;}catch(const LocatedMathError&){throw;}catch(const std::runtime_error& e){fail(n,e.what());}}
std::vector<q::Formula> math_formulas(const DocumentNode& root){std::vector<q::Formula> out;std::vector<const DocumentNode*> pending{&root};size_t count=0;while(!pending.empty()){auto n=pending.back();pending.pop_back();if(++count>65536)fail(*n,"document math traversal limit");if(n->kind=="math"||n->kind=="displaymath"){if(out.size()>=4096)fail(*n,"math formula count limit");out.push_back(math_formula(*n));}else {if(n->kind=="left-fence"||n->kind=="right-fence"||n->kind=="over"||n->kind=="atop"||n->kind=="mathtext"||n->kind=="root"||n->kind.starts_with("math-"))fail(*n,"math-only command outside math");for(auto i=n->children.rbegin();i!=n->children.rend();++i)pending.push_back(&*i);}}return out;}
}
