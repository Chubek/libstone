#include <kernir/backend.hpp>
namespace am8::kernir {
Artifact analysis_report(const Module& m) {
    verify(m);
    Json out={{"format","KernIR-analysis/1"},{"kernel",m.name},{"target",m.target},
        {"functions",m.exports},{"dependencies",m.dependencies},{"evidence",m.evidence}};
    return {"application/json",out.dump(2)};
}
Registry default_registry() {
    Registry r;
    r.add("amir",amir);r.add("c11",c_source);r.add("wasm32",wasm32);
    r.add("krnidl-input",[](const Module& m,const BackendRequest&){return interface_model(m);});
    r.add("analysis",[](const Module& m,const BackendRequest&){return analysis_report(m);});
    r.add("markdown",[](const Module& m,const BackendRequest&) {
        std::string out="# "+m.name+"\n\n## Public functions\n";
        for(auto& e:m.exports)out+="\n```c\n"+e.declaration+";\n```\n\nContract: "+e.contract+"\n";
        out+="\n## Dependencies\n";for(auto& d:m.dependencies)out+="- "+d+"\n";
        return Artifact{"text/markdown",out};
    });
    r.add("obligations",[](const Module& m,const BackendRequest&) {
        Json list=Json::array();
        for(auto& f:m.exports)for(auto kind:{"precondition","postcondition","memory-safety","effects","termination"})
            list.push_back({{"function",f.name},{"node",f.node},{"kind",kind},{"status","unknown"}});
        return Artifact{"application/json",Json({{"format","KernIR-obligations/1"},{"pending",list}}).dump(2)};
    });
    return r;
}
} // namespace am8::kernir
