#include <kernir/model.hpp>
#include <iostream>
#include <functional>
using namespace am8::kernir;
int main() {
    Json base=Json::parse(R"({
      "format":"KernIR-CFG/1", "parameters":[{"id":"p","type":"ptr32"},{"id":"x","type":"i32"}],
      "blocks":[
        {"id":"entry", "instructions":[{"op":"load","id":"v","address":"p"},{"op":"eq","id":"c","lhs":"v","rhs":"x"}], "terminator":{"op":"cbr","condition":"c","then":"left","else":"right"}},
        {"id":"left", "instructions":[{"op":"store","address":"p","value":"x"}], "terminator":{"op":"br","target":"join"}},
        {"id":"right", "instructions":[], "terminator":{"op":"br","target":"join"}},
        {"id":"join", "instructions":[{"op":"add","id":"sum","lhs":"v","rhs":"x"}], "terminator":{"op":"ret","value":"sum"}}
      ]})");
    int pass=0;
    auto valid=[&](Json j) { verify_semantic(j); ++pass; };
    auto bad=[&](std::function<void(Json&)> mutate) {
        Json j=base; mutate(j);
        try { verify_semantic(j); throw std::runtime_error("accepted malformed IR"); }
        catch(const Error&) { ++pass; }
    };
    valid(base);
    { auto j=base; j["blocks"][2]["terminator"]={{"op","br"},{"target","entry"}}; valid(j); }
    bad([](Json& j){j["format"]="KernIR/1";});
    bad([](Json& j){j["blocks"][0]["terminator"]["then"]="missing";});
    bad([](Json& j){j["blocks"][0]["terminator"]["then"]="right";});
    bad([](Json& j){j["blocks"][1]["id"]="entry";});
    bad([](Json& j){j["blocks"][0]["instructions"][1]["id"]="v";});
    bad([](Json& j){j["blocks"][3]["instructions"][0]["lhs"]="missing";});
    bad([](Json& j){j["blocks"][3]["instructions"][0]["lhs"]="c";});
    bad([](Json& j){j["blocks"][0]["instructions"][0]["address"]="x";});
    bad([](Json& j){j["blocks"][1]["instructions"][0]["value"]="p";});
    bad([](Json& j){j["blocks"][0]["terminator"]["condition"]="x";});
    bad([](Json& j){j["blocks"][0]["instructions"][1]["lhs"]="c";});
    bad([](Json& j){j["blocks"][0]["instructions"].insert(j["blocks"][0]["instructions"].begin(),{{"op","add"},{"id","early"},{"lhs","v"},{"rhs","x"}});});
    bad([](Json& j){j["blocks"][1]["instructions"].push_back({{"op","const"},{"id","local"},{"value",1}}); j["blocks"][3]["terminator"]["value"]="local";});
    bad([](Json& j){j["blocks"][0]["instructions"][0]["volatile"]=true;});
    bad([](Json& j){j["blocks"][0]["instructions"][0]["op"]="call";});
    bad([](Json& j){j["parameters"][0]["type"]="ptr64";});
    bad([](Json& j){j["blocks"][0]["instructions"].push_back({{"op","const"},{"id","n"},{"value",-1}});});
    bad([](Json& j){j["blocks"][0]["instructions"].push_back({{"op","const"},{"id","n"},{"value",4294967296ULL}});});
    bad([](Json& j){j["blocks"][0]["instructions"][0].erase("op");});
    bad([](Json& j){j["blocks"][0]["instructions"].push_back({{"op","const"},{"id","n"},{"value",1.5}});});
    bad([](Json& j){j["blocks"][0]["terminator"]["op"]="ret";});
    std::cout << pass << " semantic CFG cases passed\n";
}
