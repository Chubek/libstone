#ifndef SANDSTONE_GED_SANDSLAB_HPP
#define SANDSTONE_GED_SANDSLAB_HPP
#include <ged/adapters.hpp>
#if __has_include(<sandslab/SandSLAB.hpp>)
#include <sandslab/SandSLAB.hpp>
#else
#include <SandSLAB.hpp>
#endif
namespace ged {
// Adapt SimpleISA operands, including AMD64 memory references supported by
// the importer's expanded forms. Use SimpleISA's own address parser.
inline sandslab::Program::BinaryEncoder sandslab_encoder(
    std::shared_ptr<const ImportedProfile> imported,Session session) {
    if(!imported||session.profile()!=imported->metadata().profile)
        throw std::invalid_argument("GED SandSLAB profile mismatch");
    return [encoder=imported->bind(std::move(session))](
        const sandslab::isa::ISA& target,const std::string& op,const sandslab::Operands& args) {
        if(target.name!=encoder.session().profile().architecture)throw sandslab::Error("GED architecture mismatch");
        NamedOperands named;
        auto& operation=target.operation(op);
        if(operation.operands.size()!=args.size())throw sandslab::Error("GED operand count mismatch");
        for(auto& [key,kind]:operation.operands) {
            auto it=args.find(key);
            if(it==args.end())throw sandslab::Error("missing GED operand: "+key);
            auto& data=it->second.data;
            auto text=std::get_if<std::string>(&data);
            if(kind=="mem") {
                if(target.name!="amd64")throw sandslab::Error("GED SandSLAB bridge supports memory references only on AMD64");
                if(!text||text->empty()||text->front()!='[')throw sandslab::Error("GED memory reference required");
                auto address=target.memory(operation,key,*text);
                named.emplace(key+".disp",static_cast<std::uint64_t>(address.disp));
                if(address.base)named.emplace(key+".base",*address.base);
                if(address.index) {
                    named.emplace(key+".index",*address.index);
                    named.emplace(key+".scale_log2",*address.scale);
                }
            }else if(text){
                if(kind=="imm"||kind=="rel")throw sandslab::Error("GED integer operand required");
                auto& reg=target.reg(*text);
                if(reg.regclass!=kind)throw sandslab::Error("GED register class mismatch");
                named.emplace(key,reg.number);
            }else if(auto signed_value=std::get_if<std::int64_t>(&data)){
                named.emplace(key,static_cast<std::uint64_t>(*signed_value));
            }else named.emplace(key,std::get<std::uint64_t>(data));
        }
        auto result=encoder.encode(operation.name,named);
        if(!result)throw sandslab::Error("GED "+operation.name+": "+result.message);
        return result.bytes;
    };
}
}
#endif
