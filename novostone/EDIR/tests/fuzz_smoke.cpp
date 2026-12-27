#include <edir/EDIR.hpp>
#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>
namespace {
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void check_decode(const edir::Codec& c,const edir::Bytes& bytes){
    const auto decoded=c.decode(bytes);
    if(!decoded){
        require(decoded.consumed==0,"failure silently consumed stream input");
        if(decoded.status==edir::Status::need_more)
            require(decoded.required>bytes.size(),"need_more did not ask for more input");
        return;
    }
    require(decoded.consumed>0&&decoded.consumed<=bytes.size(),"decode consumed outside input");
    require(decoded.original.size()==decoded.consumed&&std::equal(decoded.original.begin(),
        decoded.original.end(),bytes.begin()),"decoded bytes differ from input");
    auto exact=c.encode_exact(decoded);
    require(bool(exact)&&exact.bytes==decoded.original,"exact roundtrip failed");
}
}
int main(){
    std::mt19937_64 rng(0x454449522d763132ull);std::size_t trials=0,mutations=0,constructed=0;
    for(const auto& name:edir::reference_profiles()){
        auto profile=edir::reference_profile(name);edir::Codec codec(profile);
        for(unsigned n=0;n<1024;++n){
            edir::Bytes bytes(static_cast<std::size_t>(rng()%33));
            for(auto& b:bytes)b=static_cast<uint8_t>(rng());
            check_decode(codec,bytes);++trials;
        }
        // Valid-domain operand construction plus single-bit wire mutation.
        for(const auto& form:profile.forms)for(unsigned n=0;n<128;++n){
            std::vector<uint64_t> operands;bool valid=true;
            for(const auto& op:form.operands){
                uint64_t raw=rng();
                if(op.width<64)raw&=(uint64_t(1)<<op.width)-1;
                uint64_t logical=0;
                if(op.constant)logical=*op.constant;
                else if(!edir::unpack_operand(profile,op,raw,logical)){valid=false;break;}
                operands.push_back(logical);
            }
            if(!valid)continue;
            auto encoded=codec.encode(form.id,operands);
            if(!encoded)continue;
            check_decode(codec,encoded.bytes);++constructed;
            auto mutated=encoded.bytes;
            auto offset=static_cast<size_t>(rng()%mutated.size());
            mutated[offset]^=static_cast<uint8_t>(1u<<(rng()%8));
            check_decode(codec,mutated);++mutations;
        }
        auto binary=edir::to_binary(profile);
        // CRC32C must reject every single-bit mutation in header/payload.
        for(unsigned i=0;i<64;++i){
            auto mutated=binary;mutated[rng()%mutated.size()]^=static_cast<uint8_t>(1u<<(rng()%8));
            bool rejected=false;
            try{(void)edir::from_binary(mutated);}catch(const edir::SerializationError&){rejected=true;}
            require(rejected,"single-bit transport mutation was accepted");
        }
    }
    std::cout<<"EDIR deterministic decoder fuzz: "<<trials<<" random, "<<constructed
             <<" constructed, "<<mutations<<" corrupted instructions, 384 container mutations passed\n";
}
