#pragma once
#include "tls.hpp"
#include "pe.hpp"
#include <charconv>
#include <cctype>
namespace archbfo {
struct Token { std::string text; U line=1; };
inline std::vector<Token> lex(std::string_view s,Limits l={}) {
    require(s.size()<=l.descriptor,"descriptor size limit");
    std::vector<Token> out; U line=1;
    for(std::size_t i=0;i<s.size();) {
        unsigned char c=s[i];
        if(std::isspace(c)){line+=c=='\n';++i;continue;}
        if(c=='#'||(c=='/'&&i+1<s.size()&&s[i+1]=='/')){
            while(i<s.size()&&s[i]!='\n')++i;
            continue;
        }
        auto start=i++;
        if(std::isalnum(c)||c=='_') {
            while(i<s.size()&&(std::isalnum(static_cast<unsigned char>(s[i]))||s[i]=='_'||s[i]=='.'))++i;
        } else if(i<s.size()){
            auto pair=s.substr(start,2);
            if(pair=="=="||pair=="!="||pair=="<="||pair==">="||pair=="<<"||pair==">>"||pair=="&&"||pair=="||")++i;
        }
        out.push_back({std::string(s.substr(start,i-start)),line});
    }
    out.push_back({"",line});return out;
}
inline U number(std::string_view s) {
    U n=0;int base=10;if(s.starts_with("0x")){s.remove_prefix(2);base=16;}
    auto r=std::from_chars(s.data(),s.data()+s.size(),n,base);
    require(r.ec==std::errc{}&&r.ptr==s.data()+s.size(),"invalid integer");return n;
}
struct Expr {
    std::string op;
    U literal=0;
    std::vector<Expr> args;
};
class Parser {
protected:
    std::vector<Token> tokens_;std::size_t at_=0;
public:
    explicit Parser(std::string_view s,Limits l={}):tokens_(lex(s,l)){}
    std::string_view peek()const{return tokens_.at(at_).text;}
    bool accept(std::string_view s){if(peek()!=s)return false;++at_;return true;}
    std::string take(){require(!peek().empty(),"unexpected end of descriptor");return tokens_[at_++].text;}
    void expect(std::string_view s){require(accept(s),"line "+std::to_string(tokens_[at_].line)+": expected "+std::string(s));}
    std::string id(){auto s=take();require(std::isalpha(static_cast<unsigned char>(s[0]))||s[0]=='_',"expected identifier");return s;}
    U integer(){return number(take());}
    static int precedence(std::string_view s){
        if(s=="||")return 1;
        if(s=="&&")return 2;
        if(s=="|")return 3;
        if(s=="^")return 4;
        if(s=="&")return 5;
        if(s=="=="||s=="!=")return 6;
        if(s=="<"||s==">"||s=="<="||s==">=")return 7;
        if(s=="<<"||s==">>")return 8;
        if(s=="+"||s=="-")return 9;
        if(s=="*"||s=="/"||s=="%")return 10;
        return 0;
    }
    Expr expression(int min=1,unsigned depth=0){
        require(depth<64,"expression nesting limit");Expr x;
        if(accept("(")){x=expression(1,depth+1);expect(")");}
        else if(accept("!"))x={"!",0,{expression(11,depth+1)}};
        else {
            auto t=take();
            if(std::isdigit(static_cast<unsigned char>(t[0])))x={"#",number(t),{}};
            else {
                require(std::isalpha(static_cast<unsigned char>(t[0]))||t[0]=='_', "invalid expression");
                if(accept("(")){x.op=t;if(!accept(")")){do{x.args.push_back(expression(1,depth+1));require(x.args.size()<=6,"too many function arguments");}while(accept(","));expect(")");}}
                else x={"$"+t,0,{}};
            }
        }
        unsigned chain=0;
        while(precedence(peek())>=min){
            require(++chain<=32,"expression chain limit");
            auto op=take();auto y=expression(precedence(op)+1,depth+1);x={op,0,{std::move(x),std::move(y)}};
        }
        return x;
    }
};
inline std::pair<U,U> leb(View v,U off){
    U result=0;
    for(unsigned i=0;i<10;++i){
        U b=read(v,add(off,i),1,Endian::little);
        require(i!=9 || b<=1,"ULEB overflow");result|=(b&127)<<(7*i);
        if(!(b&128))return {result,i+1};
    }throw Error("unterminated ULEB");
}
inline U decimal(View v,U off,U size){
    auto s=slice(v,off,size);U n=0;bool digit=false,ended=false;
    for(auto c:s){if(c==32){if(digit)ended=true;continue;}require(c>='0'&&c<='9'&&!ended,"invalid decimal");digit=true;n=add(mul(n,10),c-'0');}
    require(digit,"empty decimal");return n;
}
inline U hex_digit(unsigned c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    throw Error("invalid hexadecimal digit");
}
inline U hex_number(View v,U off,U count){
    require(count>0&&count<=16,"hexadecimal field width");
    U out=0;for(auto c:slice(v,off,count))out=(out<<4)|hex_digit(c);return out;
}
inline U line_extent(View v,U off,bool include_newline){
    require(off<v.size(),"line outside file");U end=off;
    while(end<v.size()&&v[end]!='\n'){require(end-off<1024,"line length limit");++end;}
    if(include_newline)return end-off+(end<v.size());
    if(end>off&&v[end-1]=='\r')--end;
    return end-off;
}
struct Eval {
    struct ScanCursor { U pos,index; };
    View bytes;Endian endian;const std::map<std::string,U,std::less<>>& env;U& gas;
    const ScanCursor* scan_cursor=nullptr;
    U operator()(const Expr& e,unsigned depth=0)const {
        require(depth<128&&gas,"expression budget exhausted");--gas;
        auto& op=e.op;auto a=[&](unsigned i){return (*this)(e.args.at(i),depth+1);};
        if(op=="#")return e.literal;
        if(op.starts_with("$")){
            if(scan_cursor && op=="$scan.pos")return scan_cursor->pos;
            if(scan_cursor && op=="$scan.index")return scan_cursor->index;
            auto i=env.find(op.substr(1));require(i!=env.end(),"unknown variable "+op);return i->second;
        }
        if(op=="if"){require(e.args.size()==3,"if arity");return a(0)?a(1):a(2);}
        if(op=="scan"){
            require(e.args.size()==4,"scan arity");
            ScanCursor cursor{a(0),0};
            U limit=a(1);
            require(cursor.pos<=bytes.size(),"scan start outside file");
            Eval step{bytes,endian,env,gas,&cursor};
            while(cursor.index<limit){
                U stride=step(e.args[2],depth+1);
                U slots=step(e.args[3],depth+1);
                require(stride&&stride<=bytes.size()-cursor.pos,"invalid scan byte stride");
                require(slots&&slots<=limit-cursor.index,"invalid scan index stride");
                cursor.pos+=stride;
                cursor.index+=slots;
            }
            return cursor.pos;
        }
        if(op=="!"){require(e.args.size()==1,"not arity");return !a(0);}
        if(op=="u8"||op=="u16"||op=="u32"||op=="u64"){require(e.args.size()==1,"read arity");return read(bytes,a(0),unsigned(number(op.substr(1)))/8,endian);}
        if(op=="line_size"||op=="line_span"){require(e.args.size()==1,"line arity");auto n=line_extent(bytes,a(0),op=="line_span");require(n<=gas,"line scan budget");gas-=n;return n;}
        if(op=="hex"){require(e.args.size()==2,"hex arity");auto off=a(0),n=a(1);return hex_number(bytes,off,n);}
        if(op=="sum8"||op=="hexsum"){
            require(e.args.size()==2,"checksum arity");auto off=a(0),n=a(1);require(n<=gas,"checksum budget");gas-=n;
            U result=0;
            if(op=="sum8"){for(auto c:slice(bytes,off,n))result=(result+c)&255;}
            else {require(!(n&1),"hex checksum width");(void)slice(bytes,off,n);for(U j=0;j<n;j+=2)result=(result+hex_number(bytes,off+j,2))&255;}
            return result;
        }
        if(op=="uleb"||op=="uleb_len"){require(e.args.size()==1,"ULEB arity");auto p=leb(bytes,a(0));return op=="uleb"?p.first:p.second;}
        if(op=="decimal"||op=="decimalz"){
            require(e.args.size()==2,"decimal arity");auto off=a(0),len=a(1);
            if(op=="decimalz"){(void)slice(bytes,off,len);auto part=slice(bytes,off,std::min<U>(len,33));len=static_cast<U>(std::find(part.begin(),part.end(),0)-part.begin());}
            require(len<=32,"decimal field limit");return decimal(bytes,off,len);
        }
        require(e.args.size()==2,"binary operator arity");
        U x=a(0);
        if(op=="&&")return x&&a(1);
        if(op=="||")return x||a(1);
        U y=a(1);
        if(op=="+")return add(x,y);
        if(op=="-")return sub(x,y);
        if(op=="*")return mul(x,y);
        if(op=="/")return div(x,y);
        if(op=="%"){require(y,"modulo zero");return x%y;}
        if(op=="align")return align(x,y);
        if(op=="elf_tls_reloc")return elf_tls_reloc(x,y);
        if(op=="pe_rva"){
            auto [offset,length]=pe_file_range(bytes,x,gas);
            require(y<=length,"PE RVA extent is not file-backed");
            return offset;
        }
        if(op=="pe_pointer_count")return pe_pointer_count(bytes,x,y,gas);
        if(op=="<<"){require(y<64&&x<=(UINT64_MAX>>y),"shift overflow");return x<<y;}
        if(op==">>"){require(y<64,"shift range");return x>>y;}
        if(op=="&")return x&y;
        if(op=="|")return x|y;
        if(op=="^")return x^y;
        if(op=="==")return x==y;
        if(op=="!=")return x!=y;
        if(op=="<")return x<y;
        if(op==">")return x>y;
        if(op=="<=")return x<=y;
        if(op==">=")return x>=y;
        throw Error("unknown operator "+op);
    }
};
inline Expr constant(U n){return {"#",n,{}};}
}
