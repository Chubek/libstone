#include <kernir/model.hpp>
#include <cassert>
#include <iostream>
#include <limits>

using namespace am8::kernir;

template<class F> void rejects(F f) {
    bool rejected=false;
    try { f(); } catch(const Error&) { rejected=true; }
    assert(rejected);
}

int main() {
    Module m;
    m.name="test"; m.filename="test.h"; m.prepared="x"; m.original="x";
    Node leaf; leaf.kind="identifier"; leaf.text="x"; leaf.origin.end=1;
    Node root; root.kind="translation-unit"; root.children={0}; root.origin.end=1;
    m.nodes={leaf,root}; m.root=1;
    const auto text=encode(m);
    const auto binary=encode_binary(m);
    assert(encode(decode(text))==text);
    assert(encode(decode_binary(binary))==text);
    auto bound=m; bound.nodes[0].declaration=1;
    assert(decode(encode(bound)).nodes[0].declaration==1);

    auto invalid=[&](auto change) {
        Json j=m; change(j);
        rejects([&]{ decode(j.dump()); });
    };
    invalid([](Json& j){j["root"]=-1;});
    invalid([](Json& j){j["root"]=1.5;});
    invalid([](Json& j){j["root"]=std::uint64_t{4294967297};});
    invalid([](Json& j){j["nodes"][1]["children"][0]=std::uint64_t{4294967296};});
    invalid([](Json& j){j["nodes"][1]["children"][0]=-1;});
    invalid([](Json& j){j["nodes"][0]["origin"]["begin"]=0.25;});
    invalid([](Json& j){j["nodes"][0]["origin"]["end"]=-1;});
    invalid([](Json& j){j["nodes"][0]["declaration"]=1.0;});
    invalid([](Json& j){j["nodes"][0]["declaration"]=std::numeric_limits<std::uint64_t>::max();});
    invalid([](Json& j){j["nodes"][1]["children"]=Json::object();});
    invalid([](Json& j){j["nodes"][1]["children"][0]=1;});
    invalid([](Json& j){j["nodes"][0]["origin"]["end"]=2;});
    invalid([](Json& j){j["format"]="KernIR/2";});
    Json with_export=m;
    with_export["exports"].push_back({{"name","f"},{"symbol","f"},{"declaration","int f(void)"},
        {"result","int"},{"parameters",Json::array()},{"node",std::uint64_t{4294967296}},
        {"definition",true},{"local",false},{"variadic",false},{"contract","unknown"},{"call_abi","unknown"}});
    rejects([&]{decode(with_export.dump());});
    Limits l; l.edges=0;
    rejects([&]{decode(text,l);});
    rejects([&]{verify(m,l);});
    l=Limits{}; l.nodes=1;
    rejects([&]{decode(text,l);});
    l=Limits{}; l.depth=1;
    rejects([&]{verify(m,l);});
    l=Limits{}; l.bytes=text.size()-1;
    rejects([&]{decode(text,l);});
    auto corrupt=binary; corrupt.back()^=1;
    rejects([&]{decode_binary(corrupt);});
    corrupt=binary; corrupt[8]^=1;
    rejects([&]{decode_binary(corrupt);});
    rejects([&]{decode_binary(binary.substr(0,binary.size()-1));});
    auto bad=m; bad.name=std::string("\xff",1);
    rejects([&]{encode(bad);});
    std::cout<<"KernIR codec boundary checks passed\n";
}
