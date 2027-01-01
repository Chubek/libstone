#pragma once
#include <kernir/model.hpp>
#include <functional>
#include <map>
#include <filesystem>
namespace am8::kernir {
struct BackendRequest {
    bool allow_opaque = false;
    bool trusted_native = false;  // User opts into host compiler execution on trusted C.
    unsigned optimization = 0;
    std::string compiler = "cc";
    std::string archiver = "ar";
    std::string neotmg = "neotmg";
    std::vector<std::string> link_arguments;
    // Opt-in C-compiler-checked frame adapters for dynamic hosts.
    std::vector<std::string> bridge_exports;
};
struct Artifact {
    std::string media_type, bytes;
};
class Registry {
    std::map<std::string,std::function<Artifact(const Module&,const BackendRequest&)>> backends_;
public:
    using Backend=std::function<Artifact(const Module&,const BackendRequest&)>;
    void add(std::string,Backend);
    std::vector<std::string> names() const;
    Artifact emit(std::string_view,const Module&,const BackendRequest& = {}) const;
};
Registry default_registry();
Artifact amir(const Module&,const BackendRequest& = {});
Artifact wasm32(const Module&,const BackendRequest& = {});
Artifact c_source(const Module&,const BackendRequest& = {});
Artifact interface_model(const Module&);
Artifact analysis_report(const Module&);
void native_build(const Module&,const std::filesystem::path&,std::string_view kind,
                  const BackendRequest&);
} // namespace am8::kernir
