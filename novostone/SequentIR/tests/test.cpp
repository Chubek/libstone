#include "sequentir/ir.hpp"
#include "sequentir/embed.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
using namespace sequentir;
namespace {
int collect(void* u,const char* p,size_t n){static_cast<std::string*>(u)->append(p,n);return 0;}
int twice(void*,const uint32_t* args,size_t n,uint32_t* result){if(n!=1)return 1;*result=args[0]*2;return 0;}
int custom(seq_context*,const char* s,seq_sink out,void* u){return out(u,s,std::char_traits<char>::length(s));}
template<class F> void reject(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}assert(failed);}
}
int main(){
    std::ifstream in("examples/sum.seq");auto p=deserialize(in);
    assert(evaluate(p,"sum",{10})==55);
    assert(evaluate(p,"resource",{4})==4);
    assert(evaluate(p,"resource",{0})==0);
    assert(evaluate(p,"wrap",{UINT32_MAX})==0);
    assert(evaluate(p,"constant",{})==42);
    auto canonical=serialize(p);assert(serialize(parse(canonical))==canonical);
    reject([&]{evaluate(p,"sum",{10},1);});
    assert(fold_constants(p));assert(evaluate(p,"constant",{})==42);
    auto unchanged=serialize(p);reject([&]{rewrite(p,[](Program& q){q.functions.clear();return true;});});assert(serialize(p)==unchanged);
    reject([]{parse("sequent 1\nfunc f u32\njoin entry x:lin:u32\nreturn 0\nend\n");});
    reject([]{parse("sequent 1\nfunc f u32\njoin entry x:lin:u32\ncut release x -> a:u32\ncut release x -> b:u32\nreturn a\nend\n");});
    reject([]{parse("sequent 1\nfunc f u32\njoin entry x:lin:u32\ncut copy x -> a:u32\nreturn a\nend\n");});
    reject([]{parse("sequent 1\nfunc f u32\njoin entry x:lin:u32 b:bool\nbranch b yes x | no\njoin yes y:lin:u32\ncut release y -> v:u32\nreturn v\njoin no\nreturn 0\nend\n");});
    reject([]{parse("sequent 1\nfunc f u32\njoin entry\nreturn 4294967296\nend\n");});
    assert(evaluate(parse("sequent 1\nfunc f u32\njoin entry x:aff:u32\nreturn 0\nend\n"),"f",{3})==0);
    auto target_c=target("c");auto b=backend("c");auto s=schedule(p,*target_c);verify_schedule(p,s);b->allocate(p,s);
    assert(s.at("sum").at("body").slot_count<=3);
    auto bad=s;bad["sum"]["body"].order={0,0};reject([&]{verify_schedule(p,bad);});
    auto independent=parse("sequent 1\nfunc f u32\njoin entry x:u32 y:u32\ncut add x 1 -> a:u32\ncut mul y 2 -> b:u32\ncut add a b -> c:u32\nreturn c\nend\n");
    assert(schedule(independent,*target_c).at("f").at("entry").order.front()==1);
    auto ext=parse("sequent 1\nextern double u32 double_native custom double_native u32\nfunc f u32\njoin entry x:u32\ncut call.double x -> y:u32\nreturn y\nend\n");
    assert(evaluate(ext,"f",{9},30,[](const External&,const std::vector<std::uint32_t>& v){return v[0]*2;})==18);
    Memory m(8);auto id=m.allocate(4);m.write(id,1,{2,3});assert(m.read(id,1,2)==std::vector<unsigned char>({2,3}));reject([&]{m.read(id,3,2);});m.release(id);reject([&]{m.release(id);});assert(m.used()==0);
    assert(layout(Type::parse("lin:u32")).size==4);
    std::unique_ptr<seq_context,decltype(&seq_destroy)> c(seq_create(),seq_destroy);assert(c);
    std::string output,reflected;seq_set_sink(c.get(),collect,&reflected);
    assert(!seq_invoke(c.get(),"std.meta.send",canonical.c_str(),collect,&output));assert(output==reflected&&output==canonical);
    output.clear();assert(!seq_invoke(c.get(),"std.library.list","",collect,&output));assert(std::count(output.begin(),output.end(),'\n')>=27);
    assert(!seq_register(c.get(),"user.echo",custom));output.clear();assert(!seq_invoke(c.get(),"user.echo","hello",collect,&output)&&output=="hello");
    assert(seq_register(c.get(),"user.echo",custom));
    assert(!seq_bind_foreign(c.get(),"double",twice,nullptr));
    auto request="f 21\n"+serialize(ext);output.clear();
    assert(!seq_invoke(c.get(),"std.eval.run",request.c_str(),collect,&output)&&output=="42");
    output.clear();request="resource\n"+canonical;
    assert(!seq_invoke(c.get(),"std.meta.function",request.c_str(),collect,&output)&&output.find("func resource")==0);
    output.clear();assert(!seq_invoke(c.get(),"std.math.sum","4294967295 2",collect,&output)&&output=="1");
    assert(seq_invoke(c.get(),"std.verify.check","bad",collect,&output));
    Registry reg;reg.analysis("facts",[](const Program& q){return analyze(q).json();});
    assert(reg.analyze("facts",p).find("\"functions\":4")!=std::string::npos);
    std::cout<<"SequentIR embedding and resource tests passed\n";
}
