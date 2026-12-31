#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace archlld::ext {
using Facts = std::map<std::string,std::string>;
enum class Action {keep,discard,order,align,entry,define,require};
struct Proposal {
    Action action;
    std::string target,value;
    bool operator==(const Proposal&) const = default;
};
struct Limits {std::size_t proposals=1024,steps=10000,bytes=1048576;};
using ScriptPolicy = std::vector<Proposal>;
void validate(const ScriptPolicy&,Limits={});
bool script_available(std::string_view language);
ScriptPolicy run_script(std::string_view language,std::string_view source,const Facts&,Limits={});
struct BinaryInput {std::string name;std::vector<std::uint8_t> bytes;};
class Registry {
public:
    using Policy=std::function<ScriptPolicy(const Facts&)>;
    using Filter=std::function<std::optional<BinaryInput>(const BinaryInput&)>;
    void add(std::string name,Policy);
    void add_filter(std::string name,Filter);
    ScriptPolicy evaluate(std::string_view name,const Facts&,Limits={}) const;
    std::optional<BinaryInput> filter(std::string_view name,const BinaryInput&,Limits={}) const;
private:
    std::map<std::string,Policy,std::less<>> policies_;
    std::map<std::string,Filter,std::less<>> filters_;
};
struct SectionPattern {std::string file,section;bool keep=false;};
struct OutputSection {std::string name;std::optional<std::uint64_t> address;std::vector<SectionPattern> patterns;};
struct LdScript {std::optional<std::string> entry;std::vector<std::string> inputs;std::vector<OutputSection> sections;};
LdScript parse_ld(std::string_view,Limits={});
// Bytewise wildcard matching, with * and ? only.
bool glob(std::string_view pattern,std::string_view name);
}
