#ifndef SANDSTONE_GED_SANDAS_HPP
#define SANDSTONE_GED_SANDAS_HPP
#include <ged/runtime.hpp>
#if __has_include(<sandstone/sdk.h>)
#include <sandstone/sdk.h>
#else
#include <sdk.h>
#endif
#include <charconv>
#include <cstdio>
namespace ged {
// SandAS owns assembly and layout. The directive encodes exactly one
// concrete EDIR form, then injects checked .byte statements via its SDK.
// The assembler must outlive this noncopyable binding.
class SandASDirective {
    sandstone_asm_t* assembler_;
    Session session_;
    std::string name_;
    static int invoke(void* user,const char* arguments,sandstone_source_sink emit,void* sink,char* error,size_t size) noexcept {
        try {
            auto& self=*static_cast<SandASDirective*>(user);
            std::string_view input(arguments?arguments:"");
            auto trim=[](std::string_view s){while(!s.empty()&&(s.front()==' '||s.front()=='\t'))s.remove_prefix(1);
                while(!s.empty()&&(s.back()==' '||s.back()=='\t'))s.remove_suffix(1);return s;};
            auto sep=input.find(',');auto form=trim(input.substr(0,sep));
            if(form.empty())throw std::invalid_argument("GED expects form[,integer...]");
            std::vector<uint64_t> args;
            while(sep!=input.npos){
                input.remove_prefix(sep+1);sep=input.find(',');auto value=trim(input.substr(0,sep));
                bool negative=value.starts_with('-');if(negative)value.remove_prefix(1);
                int base=10;if(value.starts_with("0x")){value.remove_prefix(2);base=16;}
                uint64_t n=0;auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),n,base);
                if(value.empty()||ec!=std::errc{}||end!=value.data()+value.size()||(negative&&n>uint64_t(INT64_MAX)+1))
                    throw std::invalid_argument("GED operand is not a literal integer");
                args.push_back(negative?uint64_t(0)-n:n);
            }
            const auto* descriptor=edir::find_form(self.session_.profile(),form);
            if(!descriptor||descriptor->availability!=edir::Availability::codec)
                throw std::invalid_argument("GED directive requires a concrete EDIR form");
            auto r=self.session_.encode(form,args);
            if(!r||!r.fixups.empty())throw std::runtime_error(r.message.empty()?"GED encode failed":r.message);
            // Reject forms whose emitted bytes cannot stand on their own.
            auto d=self.session_.decode(r.bytes);
            if(!d||d.consumed!=r.bytes.size()||!d.lookahead.empty()||d.form_id!=(descriptor->alias_of.empty()?descriptor->id:descriptor->alias_of))throw std::runtime_error("GED form not standalone");
            std::string text=".byte ";
            for(size_t i=0;i<r.bytes.size();++i){if(i)text+=", ";text+=std::to_string(r.bytes[i]);}
            text+='\n';return emit(sink,text.data(),text.size());
        }catch(const std::exception& e){if(error&&size)std::snprintf(error,size,"%s",e.what());return -1;}
        catch(...){if(error&&size)std::snprintf(error,size,"GED provider failure");return -1;}
    }
public:
    SandASDirective(sandstone_asm_t* assembler,Session session,std::string name=".ged")
        :assembler_(assembler),session_(std::move(session)),name_(std::move(name)) {
        if(!assembler_||sandstone_asm_register_directive(assembler_,name_.c_str(),invoke,this))
            throw std::invalid_argument("could not register GED SandAS directive");
    }
    SandASDirective(const SandASDirective&)=delete;
    SandASDirective& operator=(const SandASDirective&)=delete;
    ~SandASDirective(){if(assembler_)sandstone_asm_unregister_directive(assembler_,name_.c_str());}
};
}
#endif
