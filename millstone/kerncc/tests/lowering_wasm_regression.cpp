#include <kernir/backend.hpp>
#include <fstream>
#include <string>

using namespace am8::kernir;

int main(int argc, char** argv) {
    if(argc!=2)return 2;
    Module m;
    m.name="lowering";m.filename="lowering.c";m.prepared=" ";m.original=" ";
    m.target={{"int_bits",32}};m.evidence={{"semantic_status","checked"}};
    const Json si={{"spelling","int"},{"pointers",0u},{"unsigned",false},{"has_extent",false}};
    const Json ui={{"spelling","unsigned int"},{"pointers",0u},{"unsigned",true},{"has_extent",false}};
    auto add=[&](std::string kind,std::string text,Json type,std::vector<std::uint32_t> children={},
                 std::int64_t declaration=-1) {
        Node n;n.kind=kind;n.text=text;n.type=type;n.children=std::move(children);
        n.declaration=declaration;n.origin={0,0,1,"lowering.c"};
        m.nodes.push_back(std::move(n));return std::uint32_t(m.nodes.size()-1);
    };
    std::vector<std::uint32_t> functions;
    for(std::string name:{"land","lor","mixed_lt","mixed_div","shift","neg","complement","logical_not"}) {
        auto pa=add("parameter","a",si),pb=add("parameter","b",ui);
        auto ps=add("parameters","",nullptr,{pa,pb});
        auto decl=add("declarator",name,nullptr,{ps});
        auto a=add("identifier","a",si,{},pa),b=add("identifier","b",ui,{},pb);
        std::uint32_t expression;
        if(name=="land"||name=="lor") {
            auto one=add("number","1",si);
            auto zero_or_one=add("binary","/",ui,{one,b});
            expression=add("binary",name=="land"?"&&":"||",si,{a,zero_or_one});
        } else if(name=="neg"||name=="complement"||name=="logical_not") {
            // Keep both parameter identifier nodes reachable.
            auto unary=add("unary",name=="neg"?"-":name=="complement"?"~":"!",si,{a});
            expression=add("binary","+",ui,{unary,b});
        } else {
            auto op=name=="mixed_lt"?"<":name=="mixed_div"?"/":">>";
            expression=add("binary",op,name=="mixed_lt"?si:name=="shift"?si:ui,{a,b});
        }
        auto ret=add("return","",nullptr,{expression});
        auto body=add("compound","",nullptr,{ret});
        auto fn=add("function",name,si,{decl,body});
        functions.push_back(fn);
        Export e;e.name=name;e.symbol=name;e.node=fn;e.definition=true;e.call_abi="c-default";
        e.declaration="int f(int a, unsigned int b)";e.result="int";
        e.parameters={{"a","int a",si},{"b","unsigned int b",ui}};
        m.exports.push_back(e);
    }
    m.root=add("translation-unit","",nullptr,functions);
#ifdef TEST_AMIR
    (void)amir(m,{});
    for(int problem=0;problem<3;problem++) {
        auto copy=m;
        if(problem==0)copy.exports[0].call_abi="unknown";
        if(problem==1)copy.exports[0].parameters[0].name="other";
        if(problem==2)copy.exports[0].parameters[0].type=ui;
        try { (void)amir(copy,{});return 1; } catch(const Error&) {}
    }
#endif
    auto result=wasm32(m,{});
    std::ofstream out(argv[1],std::ios::binary);
    out.write(result.bytes.data(),result.bytes.size());
    if(!out)return 1;
    // Missing or contradictory type facts must be rejected, not guessed.
    for(auto invalid:{Json::object(),Json{{"spelling","int"},{"pointers",0u},
                                         {"unsigned",true},{"has_extent",false}}}) {
        auto copy=m;
        copy.exports[0].parameters[0].type=invalid;
        try { (void)wasm32(copy,{});return 1; } catch(const Error&) {}
    }
    {
        auto copy=m;
        copy.exports[0].parameters[0].name="other";
        try { (void)wasm32(copy,{});return 1; } catch(const Error&) {}
    }
    {
        auto copy=m;
        for(auto& n:copy.nodes)if(n.kind=="binary"&&n.text=="&&"){n.text="unsupported";break;}
        try { (void)wasm32(copy,{});return 1; } catch(const Error&) {}
    }
    {
        auto copy=m;
        for(auto& n:copy.nodes)if(n.kind=="identifier"){n.text="different";break;}
        try { (void)wasm32(copy,{});return 1; } catch(const Error&) {}
    }
    {
        auto copy=m;
        for(auto& n:copy.nodes)if(n.kind=="identifier"){n.type=ui;break;}
        try { (void)wasm32(copy,{});return 1; } catch(const Error&) {}
    }
}
