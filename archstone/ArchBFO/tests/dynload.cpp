#include "dynload_archbfo.hpp"
#include <cassert>
int main(int argc,char** argv){
    assert(argc==3);
    auto registry=archbfo::load_catalog(argv[1]);
    auto library=tourchstone::dynload::DescriptorInspection::open(registry,argv[2]);
    auto bytes=library.interface_bytes();
    assert(archbfo::as_text(bytes)=="hello-interface");
}
