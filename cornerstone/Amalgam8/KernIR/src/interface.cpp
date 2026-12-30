#include <kernir/backend.hpp>
namespace am8::kernir {
Artifact interface_model(const Module& m) {
    verify(m);
    if(m.evidence.value("semantic_status",std::string{})!="checked")
        throw Error("KrnIDL requires checked frontend semantics");
    Json functions=Json::array(),types=Json::array();
    for(const auto& e:m.exports) {
        if(!e.definition)continue;
        if(e.variadic)throw Error("KrnIDL cannot expose an unprototyped/variadic function: "+e.name);
        Json f=e; f["return_type"]=m.nodes[e.node].type;
        functions.push_back(std::move(f));
    }
    for(auto i:m.nodes[m.root].children) {
        const auto& n=m.nodes[i];
        if(n.origin.file!=m.filename)continue;
        if(n.kind=="typedef"||n.kind=="declaration")
            types.push_back({{"kind",n.kind},{"source",source(m,n)}});
    }
    if(functions.empty())throw Error("KrnIDL requires at least one defined export");
    Json out={{"format","KrnIDL-input/1"},{"kernel",m.name},{"target",m.target},
        {"functions",functions},{"types",types},{"dependencies",m.dependencies},
        {"prepared_sha256",sha256(m.prepared)},{"contracts","unknown"}};
    return {"application/json",out.dump()};
}
} // namespace am8::kernir
