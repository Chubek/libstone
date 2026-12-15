#include "objchain.h"
#include <ccamr/vm.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

const char *text(const ccamr::Value &value,const char *field)
{
    const auto *str=value.as_string();
    if(!str || str->empty() || str->find('\0')!=std::string::npos)
        throw std::runtime_error(std::string(field)+" must be a nonempty string without NULs");
    return str->c_str();
}

const ccamr::Table &table(const ccamr::Value &value,const char *field)
{
    const auto *object=ccamr::as_table_object(value);
    if(!object) throw std::runtime_error(std::string(field)+" must be a table");
    return object->table;
}

int add_inputs(const ccamr::Table &inputs,OcLinkPlan *plan,OcError *error)
{
    for(size_t i=1;i<=inputs.size();++i) {
        const auto item=inputs.raw_get_int(static_cast<std::int64_t>(i));
        if(item.as_string()) {
            if(oc_plan_input(plan,text(item,"input path"),0,error)) return -1;
        } else {
            const auto &named=table(item,"input");
            const auto *library=named.raw_field("library");
            if(!library || named.size()!=1)
                return oc_error(error,"input must be a path or a table with just 'library'");
            if(oc_plan_input(plan,text(*library,"library name"),1,error)) return -1;
        }
    }
    return 0;
}

int read_plan(const ccamr::Table &fields,OcLinkPlan *plan,OcError *error)
{
    const auto *mode=fields.raw_field("mode");
    const auto *inputs=fields.raw_field("inputs");
    const auto *entry=fields.raw_field("entry");
    const auto *dirs=fields.raw_field("search_dirs");
    if(!mode || !inputs) return oc_error(error,"plan must set 'mode' and 'inputs'");
    const size_t known=2+(entry!=nullptr)+(dirs!=nullptr);
    if(fields.size()!=known) return oc_error(error,"unexpected plan field");
    if(oc_plan_mode(plan,text(*mode,"mode"),error)) return -1;
    if(entry && oc_plan_entry(plan,text(*entry,"entry"),error)) return -1;
    if(dirs) {
        const auto &list=table(*dirs,"search_dirs");
        for(size_t i=1;i<=list.size();++i)
            if(oc_plan_search(plan,text(list.raw_get_int(static_cast<std::int64_t>(i)),
                                        "search directory"),error))
                return -1;
    }
    return add_inputs(table(*inputs,"inputs"),plan,error);
}

int run(const char *path,const char *output,OcError *error)
{
    OcLinkPlan plan{};
    plan.path=path;
    OcBytes source{};
    int rc=oc_read(path,&source,error);
    if(!rc) {
        if(!source.n || std::memchr(source.p,0,source.n)) {
            rc=oc_error(error,"empty or NUL-containing CCAMR link plan");
        } else {
            try {
                const std::string_view script(reinterpret_cast<const char *>(source.p),source.n);
                const auto result=ccamr::run_retained(script,ccamr::StateOptions{});
                rc=read_plan(table(result.value(),"link plan result"),&plan,error);
                if(!rc) rc=oc_plan_link(&plan,output,error);
            } catch(const std::exception &exception) {
                rc=oc_error(error,"%s",exception.what());
            }
        }
    }
    oc_plan_free(&plan);
    std::free(source.p);
    return rc;
}

}

int main(int argc,char **argv)
{
    const char *usage="usage: objchain-link-ccamr PLAN.lua OUTPUT\n";
    if(argc==2 && std::string_view(argv[1])=="--help") {
        std::fputs(usage,stdout);
        return 0;
    }
    if(argc!=3) {
        std::fputs(usage,stderr);
        return 2;
    }
    OcError error{};
    if(!run(argv[1],argv[2],&error)) return 0;
    std::fprintf(stderr,"objchain-link-ccamr: %s: %s\n",argv[1],error.text);
    return 1;
}
