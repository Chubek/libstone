#include "Test.hpp"
#include "libproof/weighstone/Bridge.hpp"
int main(){
    Theory theory;auto x=ivar("x"),y=ivar("y");
    auto le=[](Term a,Term b){return binary(Op::Le,a,b);};
    Judgment j{{le(x,y),le(y,integer(9))},le(x,integer(9))};
    auto cert=weighstone_bridge::prove(theory,j);CHECK(cert&&Kernel().check(theory,*cert));
    Judgment invalid{{le(x,y)},le(x,integer(9))};CHECK(!weighstone_bridge::prove(theory,invalid));
    auto forged=*cert;forged.nodes[0].weights[0]=Integer(-1);CHECK(!Kernel().check(theory,forged));
}
