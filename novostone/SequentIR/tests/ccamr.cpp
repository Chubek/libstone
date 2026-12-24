#include "sequentir/ccamr.hpp"
#include <cassert>
#include <fstream>
#include <sstream>
int main(){
    ccamr::State state;
    assert(sequentir::ccamr_bridge::install(state));
    auto r=ccamr::eval(state,R"(local source = [[sequent 1
func f u32
join entry
  cut add 20 22 -> x:u32
  return x
end
]]
local optimized = seq_native("std.rewrite.fold", source)
return seq_native("std.eval.run", "f\n" .. optimized)
)");
    if(!r.ok())throw std::runtime_error(r.message);
    assert(r.value.as_string()&&*r.value.as_string()=="42");
}
