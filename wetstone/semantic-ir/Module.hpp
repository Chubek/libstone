#pragma once
#include "DataLayout.hpp"
namespace wetstone::semantic {
struct Signature {
    Type result;
    std::vector<Type> parameters;
    bool variadic=false;
    friend bool operator==(const Signature&,const Signature&)=default;
};
enum class Linkage { Internal, External };
enum class Initializer { Declaration, ZeroFill, Bytes };
struct Global {
    Type type;
    unsigned address_space=0;
    Linkage linkage=Linkage::External;
    bool read_only=false;
    Initializer initializer=Initializer::Declaration;
    std::vector<std::uint8_t> bytes;
    friend bool operator==(const Global&,const Global&)=default;
};
enum class Effect : std::uint32_t {
    Read=1, Write=2, Allocate=4, Free=8, Atomic=16, Trap=32,
    Throw=64, Undefined=128, Observe=256, Control=512, Call=1024, Diverge=2048
};
struct EffectSet {
    std::uint32_t bits=0;
    static constexpr std::uint32_t valid_mask=4095;
    bool has(Effect f)const{return (bits&static_cast<std::uint32_t>(f))!=0;}
    void add(Effect f){bits|=static_cast<std::uint32_t>(f);}
    bool include(EffectSet other){auto old=bits;bits|=other.bits;return old!=bits;}
    static EffectSet all(){return {valid_mask};}
    friend bool operator==(const EffectSet&,const EffectSet&)=default;
};
struct External {
    Signature signature;
    // A caller-supplied effect contract, not an independently proven fact.
    // The effect analyzer defaults to all effects if no contract is present.
    std::optional<EffectSet> assumed_effects;
};
struct DefinitionFunction {
    Signature signature;
    Function function;
    Linkage linkage=Linkage::External;
};
struct Module {
    std::string name;
    DataLayout layout;
    std::map<std::string,Global> globals;
    std::map<std::string,External> externals;
    std::map<std::string,DefinitionFunction> functions;
    const Signature* signature(const std::string& name)const{
        if(auto i=functions.find(name);i!=functions.end())return &i->second.signature;
        if(auto i=externals.find(name);i!=externals.end())return &i->second.signature;
        return nullptr;
    }
};
}
