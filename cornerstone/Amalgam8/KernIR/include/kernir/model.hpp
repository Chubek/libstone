#pragma once
#include <nlohmann/json.hpp>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace am8::kernir {
using Json = nlohmann::json;
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
inline constexpr std::string_view format = "KernIR/1";
struct Limits {
    std::size_t bytes = 64u * 1024u * 1024u;
    std::size_t nodes = 500000;
    std::size_t edges = 2000000;
    std::size_t depth = 512;
};
struct Type {
    std::string spelling;
    unsigned pointers = 0;
    bool is_unsigned = false, read_only = false, has_extent = false;
    std::size_t extent = 0;
};
struct Origin {
    std::size_t begin = 0, end = 0, line = 0;
    std::string file;
};
struct Node {
    std::string kind, text;
    Origin origin;
    std::vector<std::uint32_t> children; // Post-order: children precede parents.
    Json type = nullptr;                // Checked frontend fact, or unknown.
    std::int64_t declaration = -1;      // Semantic binding, independent of tree edges.
};
struct Parameter {
    std::string name, declaration;
    Json type = nullptr;
};
struct Export {
    std::string name, symbol, declaration, result;
    std::vector<Parameter> parameters;
    std::uint32_t node = 0;
    bool definition = false, local = false, variadic = false;
    std::string contract = "unknown", call_abi = "unknown";
};
struct Module {
    std::string name, filename, original, prepared;
    Json options = Json::object(), target = Json::object(), evidence = Json::object();
    std::vector<Node> nodes;
    std::vector<Export> exports;
    std::vector<std::string> dependencies;
    std::uint32_t root = 0;
};
// nlohmann's arithmetic conversions permit negative-to-unsigned wrapping,
// truncation and floating point conversion. None is valid for IR indices.
template<class T>
inline void get_unsigned_value(const Json& value, T& out, const char* field) {
    std::uint64_t number;
    if(value.is_number_unsigned()) number = value.get<std::uint64_t>();
    else if(value.is_number_integer()) {
        const auto signed_number = value.get<std::int64_t>();
        if(signed_number < 0) throw Error(std::string("negative KernIR field: ")+field);
        number = static_cast<std::uint64_t>(signed_number);
    } else throw Error(std::string("non-integer KernIR field: ")+field);
    if(number > std::numeric_limits<T>::max())
        throw Error(std::string("out-of-range KernIR field: ")+field);
    out = static_cast<T>(number);
}
template<class T>
inline void get_unsigned_field(const Json& j, T& out, const char* field) {
    get_unsigned_value(j.at(field),out,field);
}
inline void to_json(Json& j, const Origin& o) {
    j = {{"begin",o.begin},{"end",o.end},{"line",o.line},{"file",o.file}};
}
inline void from_json(const Json& j, Origin& o) {
    get_unsigned_field(j,o.begin,"begin"); get_unsigned_field(j,o.end,"end");
    get_unsigned_field(j,o.line,"line"); j.at("file").get_to(o.file);
}
inline void to_json(Json& j, const Node& n) {
    j = {{"kind",n.kind},{"text",n.text},{"origin",n.origin},{"children",n.children},
         {"type",n.type},{"declaration",n.declaration}};
}
inline void from_json(const Json& j, Node& n) {
    j.at("kind").get_to(n.kind); j.at("text").get_to(n.text); j.at("origin").get_to(n.origin);
    const auto& children=j.at("children");
    if(!children.is_array()) throw Error("KernIR children must be an array");
    n.children.clear();
    for(const auto& child:children) {
        std::uint32_t index;
        get_unsigned_value(child,index,"child");
        n.children.push_back(index);
    }
    n.type=j.at("type");
    const auto& declaration=j.at("declaration");
    if(declaration.is_number_unsigned()) {
        const auto index=declaration.get<std::uint64_t>();
        if(index>std::uint64_t(std::numeric_limits<std::int64_t>::max()))
            throw Error("out-of-range KernIR field: declaration");
        n.declaration=static_cast<std::int64_t>(index);
    } else if(declaration.is_number_integer()) n.declaration=declaration.get<std::int64_t>();
    else throw Error("non-integer KernIR field: declaration");
}
inline void to_json(Json& j, const Parameter& p) {
    j={{"name",p.name},{"declaration",p.declaration},{"type",p.type}};
}
inline void from_json(const Json& j, Parameter& p) {
    j.at("name").get_to(p.name); j.at("declaration").get_to(p.declaration); p.type=j.at("type");
}
inline void to_json(Json& j, const Export& e) {
    j={{"name",e.name},{"symbol",e.symbol},{"declaration",e.declaration},{"result",e.result},
       {"parameters",e.parameters},{"node",e.node},{"definition",e.definition},
       {"local",e.local},{"variadic",e.variadic},{"contract",e.contract},{"call_abi",e.call_abi}};
}
inline void from_json(const Json& j, Export& e) {
    j.at("name").get_to(e.name); j.at("symbol").get_to(e.symbol);
    j.at("declaration").get_to(e.declaration); j.at("result").get_to(e.result);
    j.at("parameters").get_to(e.parameters); get_unsigned_field(j,e.node,"node");
    j.at("definition").get_to(e.definition); j.at("local").get_to(e.local);
    j.at("variadic").get_to(e.variadic); j.at("contract").get_to(e.contract); j.at("call_abi").get_to(e.call_abi);
}
inline void to_json(Json& j, const Module& m) {
    j={{"format",format},{"name",m.name},{"filename",m.filename},{"original",m.original},{"prepared",m.prepared},
       {"options",m.options},{"target",m.target},{"evidence",m.evidence},{"nodes",m.nodes},
       {"exports",m.exports},{"dependencies",m.dependencies},{"root",m.root}};
}
inline void from_json(const Json& j, Module& m) {
    if(j.at("format") != format) throw Error("unsupported KernIR format");
    j.at("name").get_to(m.name); j.at("filename").get_to(m.filename);
    j.at("original").get_to(m.original); j.at("prepared").get_to(m.prepared); m.options=j.at("options"); m.target=j.at("target");
    m.evidence=j.at("evidence"); j.at("nodes").get_to(m.nodes); j.at("exports").get_to(m.exports);
    j.at("dependencies").get_to(m.dependencies); get_unsigned_field(j,m.root,"root");
}
inline std::string_view source(const Module& m, const Node& n) {
    if(n.origin.begin > n.origin.end || n.origin.end > m.prepared.size()) throw Error("invalid source span");
    return std::string_view(m.prepared).substr(n.origin.begin,n.origin.end-n.origin.begin);
}
inline bool identifier(std::string_view s) {
    const auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(s.empty()||!alpha(s.front()))return false;
    for(char c:s)if(!alpha(c)&&!(c>='0'&&c<='9'))return false;
    return true;
}
// A single C array parameter is adjusted to a pointer by the C function
// declarator rules. Produce a typedef-compatible declaration from the
// checked source; complex multidimensional/declarator cases fail closed.
inline std::string bridge_parameter_declaration(const Parameter& p) {
    if(p.name.empty()||p.name.starts_with("__krn_")||p.declaration.starts_with("register "))return {};
    auto bracket=p.declaration.find('[');
    if(bracket==std::string::npos)return p.declaration;
    auto close=p.declaration.find(']',bracket+1);
    if(close==std::string::npos||p.declaration.find('[',bracket+1)!=std::string::npos||
       p.declaration.find_first_not_of(" \t\r\n",close+1)!=std::string::npos)return {};
    auto last=p.declaration.find_last_not_of(" \t\r\n",bracket-1);
    if(last==std::string::npos||last+1<p.name.size())return {};
    auto start=last+1-p.name.size();
    if(!start||p.declaration.substr(start,p.name.size())!=p.name||
       (p.declaration[start-1]!='*'&&p.declaration[start-1]!=' '&&p.declaration[start-1]!='\t')||
       p.declaration.substr(0,start).find('(')!=std::string::npos)return {};
    return p.declaration.substr(0,start)+"*"+p.name;
}
void verify(const Module&, Limits = {});
// Independent semantic contract; does not upgrade or interpret KernIR/1 trees.
void verify_semantic(const Json&);
std::string encode(const Module&, Limits = {});
Module decode(std::string_view, Limits = {});
std::string encode_binary(const Module&, Limits = {});
Module decode_binary(std::string_view, Limits = {});
std::string sha256(std::string_view);
} // namespace am8::kernir
