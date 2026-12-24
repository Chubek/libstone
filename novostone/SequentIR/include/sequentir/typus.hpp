#pragma once
#include "sequentir/ir.hpp"
#include "typus_embed.h"
namespace sequentir {
// Optional native Typus integration. The host chooses the checked rule book.
class TypusOracle final: public TypeOracle {
    typus_session* session_=nullptr;
    static std::string type(const Type& t){
        t.str();std::string base=t.boolean()?"BoolT":"U32";
        if(t.usage==Usage::linear)return "Linear("+base+")";
        if(t.usage==Usage::affine)return "Affine("+base+")";
        return base;
    }
    static void status(typus_status code,typus_result& r){
        std::string error=r.error?r.error:"Typus query failed";
        typus_result_dispose(&r);if(code!=TYPUS_OK)throw Error(error);
    }
    void derive(const std::string& goal){
        std::string json="{\"version\":1,\"op\":\"derive\",\"args\":{\"judgment\":\"";
        for(char c:goal){if(c=='"'||c=='\\')json+='\\';json+=c;}
        json+="\"}}";typus_result r{};auto code=typus_request(session_,json.c_str(),&r);status(code,r);
    }
public:
    TypusOracle(const std::string& sdk,const std::string& book){
        typus_result r{};auto code=typus_session_create(sdk.c_str(),0,&session_,&r);
        try{status(code,r);code=typus_load_file(session_,book.c_str(),&r);status(code,r);}
        catch(...){if(session_)typus_session_destroy(session_);throw;}
    }
    ~TypusOracle()override{typus_session_destroy(session_);}
    TypusOracle(const TypusOracle&)=delete;
    TypusOracle& operator=(const TypusOracle&)=delete;
    void compatible(const Type& a,const Type& b)override{derive("Compatible("+type(a)+","+type(b)+")");}
    void primitive(const std::string& op,const std::vector<Type>& args,const Type& result)override{
        // Verifier only calls this with recognized built-ins.
        if(args.size()!=1&&args.size()!=2)throw Error("unsupported Typus primitive arity");
        if(op.empty()||op.find_first_not_of("abcdefghijklmnopqrstuvwxyz")!=std::string::npos)throw Error("invalid Typus operation");
        std::string goal=args.size()==1?"Unary(\"":"Primitive(\"";goal+=op+"\"";
        for(const auto& a:args)goal+=","+type(a);
        goal+=","+type(result)+")";derive(goal);
    }
};
}
