#pragma once
#include "object.hpp"
#ifdef ARCHBFO_SIMDETTE
#include <simdette/data/bytes.hpp>
#endif
namespace archbfo {
inline std::size_t nul_index(View v,bool simd=true) {
#ifdef ARCHBFO_SIMDETTE
    if(simd) return simdette::data::find_byte(v,0);
#else
    (void)simd;
#endif
    return static_cast<std::size_t>(std::find(v.begin(),v.end(),0)-v.begin());
}
inline bool matches(const Descriptor& d,View bytes,Limits l={}) {
    try {std::map<std::string,U,std::less<>> env{{"size",bytes.size()}};U gas=l.operations;Eval eval{bytes,d.endian,env,gas};for(auto& p:d.probes)if(!eval(p))return false;return true;}catch(const Error&){return false;}
}
inline void bind_row(std::map<std::string,U,std::less<>>& env,const Row& row,std::string_view prefix){
    for(auto& [key,v]:row.values)env[std::string(prefix)+key]=v;
    env[std::string(prefix)+"pos"]=row.offset;
    env[std::string(prefix)+"ordinal"]=row.index;
}
inline Object decode(std::shared_ptr<const Descriptor> d,Bytes bytes,Limits l={},bool simd=true) {
    require(bool(d)&&bytes.size()<=l.file,"file limit or missing descriptor");validate(*d);
    require(matches(*d,bytes,l),"probe mismatch");
    Object out;out.format=std::move(d);out.native=std::make_shared<const Bytes>(std::move(bytes));View v=*out.native;
    auto& desc=*out.format;out.metadata.emplace("size",v.size());
    U gas=l.operations,rows_left=l.rows,string_left=l.strings;
    auto& global=out.metadata;
    Eval top{v,desc.endian,global,gas};
    for(auto& [key,e]:desc.variables)global.emplace(key,top(e));
    for(auto& e:desc.checks)require(top(e),"format constraint failed");
    for(auto& t:desc.tables){
        auto& dst=out.tables[t.name];auto& r=desc.record(t.record);
        auto run=[&](const Row* parent){
            require(gas,"table budget exhausted");--gas;
            auto env=global;
            if(parent)bind_row(env,*parent,"p.");
            Eval eval{v,desc.endian,env,gas};
            if(!eval(t.when))return;
            U count=eval(t.count),off=eval(t.offset);
            if(t.until)require(off<=count&&count<=v.size(),"table end limit");
            else require(count<=rows_left,"table row limit");
            for(U i=0;t.until?off<count:i<count;++i){
                require(rows_left,"table row limit");--rows_left;
                require(gas>=r.fields.size()+t.maps.size(),"record budget exhausted");gas-=r.fields.size()+t.maps.size();
                auto row=read_record(v,r,off,desc.endian);
                row.index=dst.size();row.parent=parent?parent->index:UINT64_MAX;
                // Record fields may themselves be called offset/index; reserved position
                // variables are spelled r.pos and r.ordinal.
                for(auto& [key,val]:row.values)env["r."+key]=val;
                env["r.pos"]=off;env["r.ordinal"]=i;env["r.index"]=row.index;
                for(auto& test:t.checks)require(eval(test),"table constraint failed: "+t.name);
                if(t.role!=Role::none){
                    Entity e;e.role=t.role;e.table=t.name;e.row=row.index;e.parent=row.parent;e.source_offset=off;
                    for(auto& m:t.maps){
                        if(m.string==2||(m.string==3&&!eval(m.args[0]))){unsigned j=m.string==2?0:4;auto str=slice(v,eval(m.args[j]),eval(m.args[j+1]));auto n=nul_index(str,simd);while(n&&str[n-1]==32)--n;require(n<=string_left,"string budget");string_left-=n;e.strings.emplace(m.key,as_text(str.first(n)));}
                        else if(m.string==1||m.string==3){
                            unsigned j=m.string==1?0:1;U start=eval(m.args[j]),length=eval(m.args[j+1]),index=eval(m.args[j+2]);
                            if(!length && !index){e.strings.emplace(m.key,"");continue;}
                            auto base=slice(v,start,length);require(index<length,"string offset outside table");
                            auto str=base.subspan(index);auto n=nul_index(str,simd);
                            require(n<str.size()&&n<=string_left,"unterminated string or string budget");
                            string_left-=n;e.strings.emplace(m.key,as_text(str.first(n)));
                        }else e.integers.emplace(m.key,eval(m.args[0]));
                    }
                    if(e.role==Role::section||e.role==Role::segment||e.role==Role::member){
                        (void)out.contents(e);require(power2_or_zero(e.get("alignment")),"bad alignment");
                    }
                    out.entities.push_back(std::move(e));
                }
                U stride=eval(t.stride);require(stride>=r.size,"table stride shorter than record");
                (void)slice(v,off,stride);off=add(off,stride);
                if(t.until)require(off<=count,"table entry exceeds extent");
                dst.push_back(std::move(row));
            }
        };
        if(t.parent.empty())run(nullptr);
        else{auto& parents=out.tables.at(t.parent);for(auto& parent:parents)run(&parent);}
    }
    return out;
}
inline Object decode(const Descriptor& d,Bytes bytes,Limits l={},bool simd=true){
    return decode(std::make_shared<const Descriptor>(d),std::move(bytes),l,simd);
}
class Registry {
    std::map<std::string,std::shared_ptr<const Descriptor>,std::less<>> formats_;
public:
    void install(Descriptor d,bool replace=false){
        validate(d);auto name=d.name;require(replace||!formats_.contains(name),"duplicate format");
        formats_[name]=std::make_shared<const Descriptor>(std::move(d));
    }
    std::shared_ptr<const Descriptor> get(std::string_view name)const{
        auto i=formats_.find(name);require(i!=formats_.end(),"unknown format");return i->second;
    }
    std::vector<std::string> formats()const{std::vector<std::string> out;for(auto& [k,v]:formats_)out.push_back(k);return out;}
    Object open(Bytes b,std::string_view requested={},Limits l={})const{
        if(!requested.empty())return decode(get(requested),std::move(b),l);
        std::shared_ptr<const Descriptor> found;
        for(auto& [name,d]:formats_)if(!d->fallback&&matches(*d,b,l)){require(!found,"ambiguous format; select explicitly");found=d;}
        require(bool(found),"unrecognized format; select raw explicitly");return decode(found,std::move(b),l);
    }
};
}
