#pragma once
#include "Kernel.hpp"
#include <functional>
namespace Firestone::proof {
// Solvers, scripts and native extensions return candidate low-level evidence;
// a success boolean, solver text or arbitrary callback never creates a theorem.
using CertificateProvider=std::function<std::optional<Certificate>(const Theory&,const Judgment&,Limits)>;
class CertificateRegistry {
    std::map<std::string,CertificateProvider> providers_;
public:
    void register_provider(std::string name,CertificateProvider provider){
        check_name(name);require(bool(provider),"empty certificate provider");
        require(providers_.emplace(std::move(name),std::move(provider)).second,"duplicate certificate provider");
    }
    CheckResult check(const std::string& name,const Theory& theory,const Judgment& claim,const Policy& policy={},Limits limits={})const{
        try{
            auto i=providers_.find(name);require(i!=providers_.end(),"unknown certificate provider");
            auto cert=i->second(theory,claim,limits);
            if(!cert)return {{},{Status::Unknown,"provider returned no evidence",{}},0};
            require(cert->claim==claim,"provider changed the requested claim");
            return Kernel().check(theory,*cert,policy,limits);
        }catch(const Error& e){return {{},{e.status(),e.what(),{}},0};}
        catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",{}},0};}
        catch(const std::exception& e){return {{},{Status::Error,e.what(),{}},0};}
    }
};
}
