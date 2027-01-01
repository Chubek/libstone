#include <kerncc/kerncc.hpp>
#include <kernir/backend.hpp>
#include <dynidl/bridge.hpp>
#include <array>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <unistd.h>

namespace kir=am8::kernir;
namespace dyn=tourchstone::dynidl;
namespace fs=std::filesystem;
struct Temp {
    fs::path path;
    Temp() {
        auto s=(fs::temp_directory_path()/"kernir-bridge-XXXXXX").string();
        if(!mkdtemp(s.data()))throw std::runtime_error("mkdtemp failed");
        path=s;
    }
    ~Temp(){std::error_code e;fs::remove_all(path,e);}
};
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    Temp tmp;
    auto module=millstone::kerncc::Compiler(millstone::kerncc::Parameters::ever_lasting()).compile({
        "bridge","bridge.c",
        "typedef struct Pair { int x; double y; } Pair;\n"
        "double score(Pair p) { return p.x + p.y; }\n"});
    kir::BackendRequest req;
    req.trusted_native=true;req.neotmg=argv[1];req.bridge_exports={"score"};
    auto output=tmp.path/"valid.so";
    kir::native_build(module,output,"shared",req);
    auto lib=dyn::Library::load(output,true);
    const auto& e=module.exports.at(0);
    kir::Json expected=e;expected["return_type"]=module.nodes.at(e.node).type;
    dyn::BridgeFunction call(lib,expected);
    struct Pair { int x; double y; } pair{4,2.5};
    double result=0;
    std::array<std::span<const std::byte>,1> args={std::as_bytes(std::span(&pair,1))};
    call(std::as_writable_bytes(std::span(&result,1)),args);
    assert(result==6.5);
    bool rejected=false;
    try {
        expected["parameters"][0]["type"]["abi"]["fields"][0]["offset"]=1;
        dyn::BridgeFunction bad(lib,expected);
    } catch(const kir::Error&) {rejected=true;}
    assert(rejected);
    // The host compiler, not just the JSON comparator, rejects an incorrect
    // object layout and leaves no published native artifact.
    module.exports[0].parameters[0].type["abi"]["fields"][0]["offset"]=1;
    auto bad=tmp.path/"bad.so";rejected=false;
    try {kir::native_build(module,bad,"shared",req);}
    catch(const kir::Error&) {rejected=true;}
    assert(rejected&&!fs::exists(bad));
    std::cout<<"checked native frame adapter and layout rejection passed\n";
}
