#pragma once
#include "runtime.hpp"
namespace archbfo {
class Editor {
    const Object& source_;Bytes bytes_;Limits limits_;
public:
    explicit Editor(const Object& o,Limits l={}):source_(o),bytes_(*o.native),limits_(l){}
    void field(std::string_view table,U row,std::string_view name,U value){
        auto& rows=source_.tables.at(std::string(table));require(row<rows.size(),"row out of range");
        for(auto& t:source_.format->tables)if(t.name==table){
            auto& record=source_.format->record(t.record);
            for(auto& f:record.fields)if(f.name==name){put(bytes_,add(rows[row].offset,f.offset),f.width,value,source_.format->endian);return;}
        }throw Error("field not found");
    }
    void replace(const Entity& e,View bytes){
        auto old=source_.contents(e);require(bytes.size()==old.size(),"replacement must preserve file extent");
        if(!bytes.empty())std::copy(bytes.begin(),bytes.end(),bytes_.begin()+e.get("offset"));
    }
    void patch(U off,View bytes){(void)slice(bytes_,off,bytes.size());std::copy(bytes.begin(),bytes.end(),bytes_.begin()+off);}
    Object finish()const{return decode(source_.format,bytes_,limits_);}
};
class Layout {
    Bytes bytes_;Limits limits_;Endian endian_;
public:
    explicit Layout(Endian e,Limits l={}):limits_(l),endian_(e){}
    U reserve(U size,U alignment=1){
        U off=align(bytes_.size(),alignment),end=add(off,size);
        require(end<=limits_.file,"output size limit");bytes_.resize(end);return off;
    }
    U append(View bytes,U alignment=1){U off=reserve(bytes.size(),alignment);std::copy(bytes.begin(),bytes.end(),bytes_.begin()+off);return off;}
    void field(U off,unsigned width,U value){put(bytes_,off,width,value,endian_);}
    void record(U off,const Record& r,const std::map<std::string,U,std::less<>>& values){
        (void)slice(bytes_,off,r.size);
        for(auto& [key,value]:values){
            auto i=std::find_if(r.fields.begin(),r.fields.end(),[&](auto& f){return f.name==key;});
            require(i!=r.fields.end(),"unknown output field");field(add(off,i->offset),i->width,value);
        }
    }
    Object finish(std::shared_ptr<const Descriptor> descriptor)const{
        require(descriptor&&descriptor->endian==endian_,"layout format endian mismatch");return decode(std::move(descriptor),bytes_,limits_);
    }
    const Bytes& bytes()const{return bytes_;}
};
inline Object build(std::shared_ptr<const Descriptor> d,std::string_view recipe,
                    const std::map<std::string,Bytes,std::less<>>& blobs,
                    std::map<std::string,U,std::less<>> parameters={},Limits l={}){
    require(bool(d),"missing output descriptor");validate(*d);
    auto it=std::find_if(d->layouts.begin(),d->layouts.end(),[&](auto& x){return x.name==recipe;});
    require(it!=d->layouts.end(),"unknown layout recipe");Layout output(d->endian,l);U gas=l.operations;
    for(auto& s:it->steps){
        Eval eval{output.bytes(),d->endian,parameters,gas};
        if(s.kind==LayoutStep::Kind::field){auto off=eval(s.a),value=eval(s.c);output.field(off,s.width,value);}
        else {
            U off=0,length=0,alignment=eval(s.b);
            if(s.kind==LayoutStep::Kind::reserve){length=eval(s.a);off=output.reserve(length,alignment);}
            else{auto b=blobs.find(s.name);require(b!=blobs.end(),"missing layout blob");length=b->second.size();off=output.append(b->second,alignment);}
            require(parameters.emplace(s.name+".offset",off).second&&parameters.emplace(s.name+".size",length).second,"layout parameter collision");
        }
    }return output.finish(std::move(d));
}
inline Bytes emit_exact(const Object& obj){return *obj.native;}
inline Bytes convert(const Object& obj,const Descriptor& target){
    require(target.name==obj.format->name,"cross-format conversion requires explicit loss/ABI policy");
    return emit_exact(decode(target,*obj.native));
}
}
