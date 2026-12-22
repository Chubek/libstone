#include <quoinstone/math.hpp>
#include <cctype>
#include <stdexcept>
namespace quoinstone::document {
namespace q=postscript::math;
namespace {
q::Node row(const std::vector<DocumentNode>&,size_t depth=0);
q::Node atom(q::Kind k,std::string s){return {k,std::move(s),{}};}
q::Node make(q::Kind k,std::vector<q::Node> children){return {k,{},std::move(children)};}
void chars(std::vector<q::Node>& out,std::string_view text){
    for(size_t i=0;i<text.size();){
        unsigned char c=text[i];size_t len=c<128?1:c<224?2:c<240?3:4;if(len>text.size()-i)throw std::runtime_error("invalid math text");
        auto s=std::string(text.substr(i,len));i+=len;
        if(c<128&&std::isspace(c))continue;
        if(c<128&&std::isdigit(c)){out.push_back(atom(q::Kind::number,std::move(s)));continue;}
        bool op=(c<128&&!std::isalpha(c))||s=="×"||s=="·"||s=="≤"||s=="≥"||s=="≠"||s=="±"||s=="→"||s=="∑"||s=="∫"||s=="∞"||s=="…"||s=="−";
        out.push_back(atom(op?q::Kind::oper:q::Kind::identifier,std::move(s)));
    }
}
q::Node node(const DocumentNode& n,size_t depth){
    if(depth>128)throw std::runtime_error("math nesting limit");
    if(n.kind=="group"||n.kind=="math"||n.kind=="displaymath")return row(n.children,depth+1);
    if(n.kind=="text"){std::vector<q::Node> a;chars(a,n.text);return a.size()==1?std::move(a[0]):make(q::Kind::row,std::move(a));}
    if(n.kind=="mathtext")return atom(q::Kind::text,plain_text(n));
    if(n.kind=="frac"||n.kind=="sqrt"||n.kind=="root"){std::vector<q::Node> a;for(auto& c:n.children)a.push_back(node(c,depth+1));return make(n.kind=="frac"?q::Kind::fraction:n.kind=="root"?q::Kind::root:q::Kind::radical,std::move(a));}
    throw std::runtime_error("unsupported math node: "+n.kind);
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
            auto delim=[](const DocumentNode& d){auto s=plain_text(d);return s=="."?make(q::Kind::row,{}):atom(q::Kind::oper,s);};
            std::vector<DocumentNode> inside(children.begin()+i+1,children.begin()+j);
            out.push_back(make(q::Kind::fenced,{delim(n),row(inside,level+1),delim(children[j])}));i=j;continue;
        }
        if(n.kind=="text"){chars(out,n.text);continue;}
        if(n.kind=="sup"||n.kind=="sub"){
            if(out.empty()||n.children.size()!=1)throw std::runtime_error("script requires a base and one argument");
            auto base=std::move(out.back());out.pop_back();auto arg=node(n.children[0],level+1);
            bool sub=n.kind=="sub";
            if(base.kind==q::Kind::subsup||(sub&&base.kind==q::Kind::sub)||(!sub&&base.kind==q::Kind::sup))throw std::runtime_error("duplicate math script");
            if(sub&&base.kind==q::Kind::sup){auto exponent=std::move(base.children[1]);out.push_back(make(q::Kind::subsup,{std::move(base.children[0]),std::move(arg),std::move(exponent)}));}
            else if(!sub&&base.kind==q::Kind::sub){base.kind=q::Kind::subsup;base.children.push_back(std::move(arg));out.push_back(std::move(base));}
            else out.push_back(make(sub?q::Kind::sub:q::Kind::sup,{std::move(base),std::move(arg)}));
        }else out.push_back(node(n,level+1));
    }
    return make(q::Kind::row,std::move(out));
}
}
q::Formula math_formula(const DocumentNode& n){if(n.kind!="math"&&n.kind!="displaymath")throw std::runtime_error("math formula node expected");q::Formula f{row(n.children),n.kind=="displaymath"};q::validate(f.root);return f;}
std::vector<q::Formula> math_formulas(const DocumentNode& root){std::vector<q::Formula> out;auto visit=[&](auto&& self,const DocumentNode& n)->void{if(n.kind=="math"||n.kind=="displaymath")out.push_back(math_formula(n));else {if(n.kind=="left-fence"||n.kind=="right-fence"||n.kind=="over"||n.kind=="atop"||n.kind=="mathtext"||n.kind=="root")throw std::runtime_error("math-only command outside math");for(auto& c:n.children)self(self,c);}};visit(visit,root);return out;}
}
