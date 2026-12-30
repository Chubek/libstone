#pragma once
#include "Eval.hpp"
namespace Henpeck::proofgen {
namespace argument_detail {
class Parser {
    const Program& p_;
    std::string_view input_;
    std::size_t cursor_{};
    Budget& budget_;
    std::size_t& nodes_;
    void ws(){while(cursor_<input_.size()&&(input_[cursor_]==' '||input_[cursor_]=='\n'||input_[cursor_]=='\t'||input_[cursor_]=='\r'))++cursor_;}
    bool next(char c){ws();return cursor_<input_.size()&&input_[cursor_]==c;}
    void expect(char c){require(next(c),"invalid input value syntax");++cursor_;}
    std::string atom(){ws();auto start=cursor_;while(cursor_<input_.size()){
        char c=input_[cursor_];if(c=='('||c==')'||c==','||c==' '||c=='\t'||c=='\n'||c=='\r')break;++cursor_;}
        require(cursor_>start,"expected input atom");return std::string(input_.substr(start,cursor_-start));
    }
    Value value(const Type& t,std::size_t d){
        budget_.tick();budget_.depth(d);bounded(d<=512,"argument depth limit");
        bounded(++nodes_<=budget_.limits().nodes,"argument node limit");
        if(t.kind==Ty::Unit){expect('(');expect(')');return unit_value();}
        if(t.kind==Ty::Bool){auto a=atom();require(a=="true"||a=="false","invalid Bool argument");return boolean_value(a=="true");}
        if(numeric(t))return numeric_value(literal(atom(),t,budget_.limits()),t);
        if(t.kind==Ty::Pair){expect('(');auto a=value(t.args[0],d+1);expect(',');auto b=value(t.args[1],d+1);expect(')');return pair_value(std::move(a),std::move(b));}
        if(t.kind==Ty::Data){
            auto name=atom();auto& c=constructor(datatype(p_,t.name),name);expect('(');
            std::vector<Value> fields;for(std::size_t i=0;i<c.fields.size();++i){if(i)expect(',');fields.push_back(value(c.fields[i],d+1));}
            expect(')');return data_value(t,std::move(name),std::move(fields));
        }
        throw Error("external higher-order input must be a checked IR term");
    }
public:
    Parser(const Program& p,std::string_view input,Budget& budget,std::size_t& nodes)
        :p_(p),input_(input),budget_(budget),nodes_(nodes){}
    Value parse(const Type& t){auto v=value(t,0);ws();require(cursor_==input_.size(),"trailing input syntax");return v;}
};
}
inline std::vector<Value> parse_arguments(const Program& p,const std::vector<std::string>& args,Limits l={}){
    verify(p,l);auto& f=entry(p);require(args.size()==f.params.size(),"entry argument count mismatch");
    Budget budget(l);
    std::size_t remaining_bytes=l.bytes,nodes=0;
    std::vector<Value> out;
    for(std::size_t i=0;i<args.size();++i){
        bounded(args[i].size()<=remaining_bytes,"argument byte limit");
        remaining_bytes-=args[i].size();
        out.push_back(argument_detail::Parser(p,args[i],budget,nodes).parse(f.params[i].type));
    }
    return out;
}
}
