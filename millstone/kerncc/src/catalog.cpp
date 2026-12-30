#include <kerncc/catalog.hpp>
#include <algorithm>
#include <set>
#include <sstream>
namespace millstone::kerncc {
namespace {
std::string trim(std::string_view s) {
    auto a=s.find_first_not_of(" \t\r"); if(a==s.npos)return {};
    return std::string(s.substr(a,s.find_last_not_of(" \t\r")-a+1));
}
bool simple(std::string_view s) {
    return !s.empty()&&s.size()<256&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-+.")==s.npos;
}
std::filesystem::path contained(const std::filesystem::path& root,const std::string& path) {
    if(path.empty()||path.find_first_of("\r\n\"\\")!=std::string::npos)throw Error("invalid manifest path");
    std::error_code ec;
    auto p=std::filesystem::canonical(root/path,ec);
    if(ec)throw Error("cannot resolve manifest path '"+path+"': "+ec.message());
    auto relative=p.lexically_relative(root);
    if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")throw Error("manifest path escaped root");
    if(p.string().find_first_of("\r\n\"\\")!=std::string::npos)throw Error("manifest path cannot be represented in a C include");
    return p;
}
} // namespace
Catalog Catalog::read(const std::filesystem::path& dir) {
    Catalog c; std::error_code ec; c.root_=std::filesystem::canonical(dir,ec);
    if(ec)throw Error("cannot resolve catalog root '"+dir.string()+"': "+ec.message());
    auto data=read_file(c.root_/"MANIFEST.yaml",16u*1024u*1024u);
    std::istringstream input(data); std::string line; bool modules=false, deps=false;
    KernelRecord e; bool in_record=false, description=false; std::set<std::string> seen;
    auto finish=[&] {
        if(!in_record)return;
        if(!simple(e.name)||e.header.empty()||(!e.macro.empty()&&!am8::kernir::identifier(e.macro))||
           (e.macro.empty()&&e.implementation!="static-inline"&&e.implementation!="static-data"))
            throw Error("invalid catalog record: "+e.name);
        if(!c.records_.emplace(e.name,e).second)throw Error("duplicate catalog record: "+e.name);
        e={}; deps=false; description=false; in_record=false; seen.clear();
    };
    auto adddep=[&](std::string d) {
        d=trim(d);
        if(d.size()>=2&&((d.front()=='"'&&d.back()=='"')||(d.front()=='\''&&d.back()=='\'')))d=d.substr(1,d.size()-2);
        if(!simple(d)||std::find(e.dependencies.begin(),e.dependencies.end(),d)!=e.dependencies.end())
            throw Error("invalid or duplicate catalog dependency: "+d);
        e.dependencies.push_back(d);
    };
    while(std::getline(input,line)) {
        if(!modules){if(trim(line)=="modules:")modules=true;continue;}
        if(line.starts_with("- name: ")){finish();in_record=true;e.name=trim(line.substr(8));continue;}
        if(line.starts_with("  - ")&&deps){adddep(line.substr(4));continue;}
        if(trim(line).empty()||trim(line).starts_with("#"))continue;
        if(line=="project_files:")break;
        if(!in_record)throw Error("manifest property outside a module record");
        if(!line.starts_with("  "))throw Error("unsupported manifest module syntax");
        if(line.starts_with("    ")&&description&&line.find(':')==std::string::npos)continue;
        description=false;
        deps=false;
        auto field=[&](const char* key) {
            if(!seen.insert(key).second)throw Error("duplicate catalog field '"+std::string(key)+"' in "+e.name);
        };
        if(line.starts_with("  header: ")) {field("header");e.header=trim(line.substr(10));}
        else if(line.starts_with("  macro: ")) {field("macro");e.macro=trim(line.substr(9));}
        else if(line.starts_with("  implementation: ")) {field("implementation");e.implementation=trim(line.substr(18));}
        else if(line.starts_with("  dependencies:")) {
            field("dependencies");
            auto v=trim(line.substr(15));
            if(v.empty()){deps=true;continue;}
            if(v.front()!='['||v.back()!=']')throw Error("unsupported manifest dependency syntax");
            auto body=v.substr(1,v.size()-2);
            if(!trim(body).empty()) {
                std::size_t start=0;
                for(;;) {
                    auto end=body.find(',',start);
                    auto item=trim(std::string_view(body).substr(start,end==std::string::npos?end:end-start));
                    if(item.empty())throw Error("empty catalog dependency in "+e.name);
                    adddep(item);
                    if(end==std::string::npos)break;
                    start=end+1;
                }
            }
        }
        else if(line.starts_with("  header:")||line.starts_with("  macro:")||
                line.starts_with("  implementation:"))
            throw Error("unsupported catalog field syntax in "+e.name);
        else {
            // Descriptive scalar properties are ignored, but nested YAML and
            // malformed keys must not hide a second control property.
            auto colon=line.find(':',2);
            auto key=std::string_view(line).substr(2,colon==std::string::npos?colon:colon-2);
            if(colon==std::string::npos||key.empty()||
               key.find_first_not_of("abcdefghijklmnopqrstuvwxyz_")!=key.npos)
                throw Error("unsupported catalog property syntax in "+e.name);
            field(std::string(key).c_str());
            description=true;
        }
    }
    finish(); if(c.records_.empty())throw Error("empty Millstone catalog"); return c;
}
const KernelRecord& Catalog::at(std::string_view name) const {
    auto i=records_.find(std::string(name)); if(i==records_.end())throw Error("unknown kernel: "+std::string(name)); return i->second;
}
std::vector<KernelRecord> Catalog::closure(std::string_view name) const {
    std::set<std::string> active,done; std::vector<KernelRecord> out;
    auto visit=[&](auto&& self,std::string_view n,std::size_t depth)->void {
        if(depth>512)throw Error("catalog dependency depth limit");
        auto& e=at(n); if(done.contains(e.name))return;
        if(!active.insert(e.name).second)throw Error("cyclic catalog dependency: "+e.name);
        for(auto& d:e.dependencies)self(self,d,depth+1);
        active.erase(e.name);done.insert(e.name);out.push_back(e);
    };
    visit(visit,name,0); return out;
}
Module Catalog::compile(std::string_view name,Parameters p,const std::vector<Filter>& filters) const {
    auto plan=closure(name); std::string preamble; Json records=Json::array();
    auto root=contained(root_,plan.back().header);
    p.includes.push_back((root_/"kernels").string());
    for(const auto& e:plan) {
        auto path=contained(root_,e.header);
        if(!e.macro.empty())p.defines.push_back(e.macro+"=1");
        if(e.name!=name)preamble+="#include \""+path.string()+"\"\n";
        records.push_back({{"name",e.name},{"header",e.header},{"macro",e.macro}});
    }
    preamble+="#line 1 \""+root.string()+"\"\n";
    auto bytes=read_file(root,p.limits.bytes);
    Compiler c(std::move(p)); for(auto& f:filters)c.add_filter(f);
    auto m=c.compile({std::string(name),root.string(),preamble+bytes});
    m.evidence["catalog_closure"]=std::move(records); return m;
}
} // namespace millstone::kerncc
