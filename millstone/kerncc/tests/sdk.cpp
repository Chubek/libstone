#include <kerncc/kerncc.hpp>
#include <kerncc/catalog.hpp>
#include <kernir/backend.hpp>
#include <dynidl/krnidl.hpp>
#include <cassert>
#include <iostream>
using namespace millstone::kerncc;
using namespace am8::kernir;
template<class F> void rejects(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}assert(failed);}
int main(int argc,char** argv){
    assert(argc==3);
    const auto source=Input{"math","math.h","int f(int a){return a+VALUE;}"};
    Compiler fast;fast.add_filter({"define",[](const Input& i){return "#define VALUE 4\n"+i.bytes;}});
    auto a=fast.compile(source);
    assert(a.options["preset"]=="One-and-Done"&&!a.evidence.contains("analysis"));
    assert(a.exports.size()==1&&a.exports[0].name=="f");
    auto p=Parameters::ever_lasting();
    Compiler slow(p);slow.add_filter({"define",[](const Input&i){return "#define VALUE 4\n"+i.bytes;}});
    auto b=slow.compile(source);
    assert(b.options["preset"]=="Ever-Lasting"&&b.evidence.contains("analysis"));
    assert(b.evidence["filter_chain"][0].contains("after"));
    assert(a.prepared==b.prepared);
    p.collect_analysis=false;slow.parameters(p);
    assert(!slow.compile(source).evidence.contains("analysis"));
    auto bytes=encode(b);auto bin=encode_binary(b);
    assert(encode(decode(bytes))==bytes&&encode(decode_binary(bin))==bytes);
    bin.back()^=1;rejects([&]{decode_binary(bin);});
    auto bad=b;bad.nodes[bad.root].children.push_back(bad.root);rejects([&]{verify(bad);});
    rejects([&]{fast.compile({"bad","bad.h","int a( {"});});
    rejects([&]{fast.add_filter({"define",[](const Input&i){return i.bytes;}});});
    Compiler reject;reject.add_filter({"bad",[](const Input&)->std::string{throw Error("rejected");}});
    rejects([&]{reject.compile(source);});
    auto catalog=Catalog::read(argv[1]);assert(catalog.records().size()>=2800&&catalog.closure("ring").size()==1);
    auto reg=default_registry();assert(reg.emit("amir",b).bytes.find("f")!=std::string::npos);
    assert(reg.emit("wasm32",b).bytes.substr(0,4)==std::string("\0asm",4));
    rejects([&]{reg.emit("missing",b);});
    auto interface=tourchstone::dynidl::inspect(argv[2]);
    assert(interface.data()["format"]=="KrnIDL/1");
    rejects([&]{tourchstone::dynidl::Library::load(argv[2],false);});
    std::function<int(int,int)> add;
    {
        auto library=tourchstone::dynidl::Library::load(argv[2],true);
        add=library.function<int,int,int>("add");
        auto sq=library.function<unsigned,unsigned>("sq");
        assert(sq(9)==81);
        rejects([&]{library.function<double,int,int>("add");});
        rejects([&]{library.function<int,int>("add");});
        rejects([&]{library.function<int,int,int>("missing");});
    }
    for(int i=-100;i<=100;i++)for(int j=-100;j<=100;j++)assert(add(i,j)==i+j);
    std::cout<<"C++ SDK: 40401 native differential calls, presets, filters, framing and rejection checks passed\n";
}
