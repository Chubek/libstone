#ifndef SANDSTONE_GED_ADAPTERS_HPP
#define SANDSTONE_GED_ADAPTERS_HPP
#include <ged/runtime.hpp>
#include <edir/adapters.hpp>
#include <map>
namespace ged {
enum class Source { archml, simple_isa };
using NamedOperands=std::map<std::string,std::uint64_t,std::less<>>;
class SourceEncoder {
    Session session_;
    std::map<std::string,std::vector<std::size_t>,std::less<>> forms_;
    friend class ImportedProfile;
    SourceEncoder(Session,const edir::adapters::ImportResult&);
public:
    const Session& session() const noexcept{return session_;}
    EncodeResult encode(std::string_view source_id,const NamedOperands&) const;
};
class ImportedProfile {
    edir::adapters::ImportResult import_;
public:
    explicit ImportedProfile(edir::adapters::ImportResult);
    static ImportedProfile dsymspec(const ::dsymspec_target&,edir::adapters::ImportOptions={});
    static ImportedProfile load(Source,const std::filesystem::path&,edir::adapters::ImportOptions={});
    const edir::adapters::ImportResult& metadata() const noexcept{return import_;}
    Session install(Runtime&,Context={},bool replace=false) const;
    // Resolve only the source operation and its expanded variants. No
    // implicit mnemonic fallback or guess at a missing operand.
    SourceEncoder bind(Session) const;
    EncodeResult encode(const Session&,std::string_view source_id,const NamedOperands&) const;
};
}
#endif
