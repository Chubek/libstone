#include <kernir/backend.hpp>
#include <dynidl/krnidl.hpp>
#include <dynload.h>
#include <climits>
#include <filesystem>
#include <fstream>
#include <stdexcept>
using namespace am8::kernir;

// This object-only test isolates native_build from the separately built loader.
namespace am8::kernir {
Artifact c_source(const Module&,const BackendRequest&) {
    return {"text/c","int add(int a, int b) { return a+b; }\n"};
}
Artifact interface_model(const Module&) { throw Error("unexpected shared build"); }
std::string sha256(std::string_view) { throw Error("unexpected dependency"); }
}
extern "C" {
const char* tdyn_last_error() { return "unexpected loader call"; }
tdyn_status_t tdyn_library_open(const char*,uint32_t,tdyn_library_t**) { return TDYN_NOT_FOUND; }
void tdyn_library_close(tdyn_library_t*) {}
tdyn_status_t tdyn_library_krnidl(const tdyn_library_t*,const void**,size_t*) { return TDYN_NOT_FOUND; }
tdyn_status_t tdyn_library_find_symbol_info(const tdyn_library_t*,const char*,tdyn_symbol_table_t,tdyn_symbol_info_t*) { return TDYN_NOT_FOUND; }
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    Json t={{"spelling","float"},{"pointers",0},{"has_extent",false}};
    if(tourchstone::dynidl::scalar<float>(t)) return 5;
    t["spelling"]="double";
    if(tourchstone::dynidl::scalar<double>(t)) return 6;
    t["spelling"]="int";
    if(!tourchstone::dynidl::scalar<int>(t)) return 7;
    Module m;
    m.evidence["semantic_status"]="checked";
    m.target={{"char_bits",CHAR_BIT},{"short_bits",sizeof(short)*CHAR_BIT},
      {"int_bits",sizeof(int)*CHAR_BIT},{"long_bits",sizeof(long)*CHAR_BIT},
      {"long_long_bits",sizeof(long long)*CHAR_BIT},{"pointer_bits",sizeof(void*)*CHAR_BIT},
      {"char_signed",char(-1)<0},{"int_alignment",alignof(int)},
      {"pointer_alignment",alignof(void*)},{"float_alignment",alignof(float)},
      {"double_alignment",alignof(double)}};
    Export e; e.name="add"; e.symbol="add"; e.result="int"; e.definition=true;
    e.call_abi="c-default";
    e.parameters={{"a","int a",nullptr},{"b","int b",nullptr}};
    m.exports.push_back(e);
    BackendRequest r; r.trusted_native=true;
    const auto path=std::filesystem::path(argv[1])/"worker4.o";
    native_build(m,path,"object",r);
    const auto size=std::filesystem::file_size(path);
    m.target["int_alignment"]=alignof(int)+1;
    try { native_build(m,path,"object",r); return 3; }
    catch(const Error&) {}
    if(std::filesystem::file_size(path)!=size) return 4;
    return 0;
}
