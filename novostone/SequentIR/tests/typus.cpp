#include "sequentir/typus.hpp"
#include <fstream>
#include <cassert>
int main(){
    std::ifstream in("examples/sum.seq");
    auto p=sequentir::deserialize(in);
    sequentir::TypusOracle oracle("../../moonstone/typus","spec/SequentIR.typ");
    sequentir::verify_with(p,oracle);
    bool rejected=false;
    try{oracle.compatible(sequentir::Type::parse("bool"),sequentir::Type::parse("u32"));}
    catch(const sequentir::Error&){rejected=true;}
    assert(rejected);
}
