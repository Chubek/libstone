#include <ged/GED.hpp>
#include <array>
#include <iostream>
int main(){
    ged::Limits limits;limits.decode_cache_entries=64;limits.byte_table=true;
    ged::Runtime runtime(limits);
    auto profile=edir::reference_profile("wasm-mini");
    auto name=profile.name;runtime.install(std::move(profile));
    auto session=runtime.open(name);
    auto d=session.decode(std::array<uint8_t,3>{0x41,0x83,0});
    if(!d)return 1;
    auto exact=session.exact(d),canonical=session.canonical(d);
    if(!exact||!canonical||exact.bytes.size()!=3||canonical.bytes.size()!=2)return 1;
    std::cout<<d.form_id<<" exact="<<exact.bytes.size()<<" canonical="<<canonical.bytes.size()<<'\n';
}
