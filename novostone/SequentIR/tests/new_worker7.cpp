#include "sequentir/serialization.hpp"
#include <cassert>
#include <string>

using namespace sequentir;
template<class F> void reject(F f) {
    bool failed = false;
    try { f(); } catch (const Error&) { failed = true; }
    assert(failed);
}
int main() {
    const auto p = parse(
        "sequent 1\nextern ext u32 native pkg.mod native u32\n"
        "func f u32\njoin entry x:u32 b:bool\n"
        "cut call.ext x -> y:u32\nbranch b yes y | no y\n"
        "join yes z:u32\njump no z\njoin no a:u32\nreturn a\nend\n");
    const auto text = serialize(p);
    const auto binary = serialize_binary(p);
    assert(binary.substr(0, 4) == "SQIR");
    assert(binary.size() == text.size() + binary_header_size);
    assert(serialize(deserialize_binary(binary)) == text);
    assert(serialize_binary(deserialize_binary(binary)) == binary);
    assert(serialize_binary(p, binary.size()) == binary);
    assert(serialize(deserialize_binary(binary, binary.size())) == text);
    reject([&] { serialize_binary(p, binary.size()-1); });
    reject([&] { deserialize_binary(binary, binary.size()-1); });
    reject([&] { serialize_binary(p, 0); });
    for (std::size_t n = 0; n < binary.size(); ++n)
        reject([&] { deserialize_binary(std::string_view(binary).substr(0, n)); });
    auto bad = binary; bad[0] = 'X';
    reject([&] { deserialize_binary(bad); });
    bad = binary; bad[4] = char(0xff);
    reject([&] { deserialize_binary(bad); });
    bad = binary + "x";
    reject([&] { deserialize_binary(bad); });
    bad = binary; bad[binary_header_size] = 'X';
    reject([&] { deserialize_binary(bad); });
    auto invalid = p; invalid.functions.clear();
    reject([&] { serialize_binary(invalid); });

    // The envelope limit cannot override the underlying text format's limit.
    // A long valid identifier gives an exact boundary without millions of IR nodes.
    auto large = parse("sequent 1\nfunc f u32\njoin entry\nreturn 0\nend\n");
    const auto base_size = serialize(large).size();
    large.functions[0].name.append(binary_payload_limit - base_size, 'a');
    const auto larger_limit = binary_default_limit + 1;
    const auto at_limit = serialize_binary(large, larger_limit);
    assert(at_limit.size() == binary_default_limit);
    assert(serialize(deserialize_binary(at_limit, larger_limit)).size() == binary_payload_limit);
    large.functions[0].name.push_back('a');
    reject([&] { serialize_binary(large, larger_limit); });

    // A well-framed oversized payload must also be rejected before parsing.
    auto oversized = at_limit;
    oversized.push_back('\n');
    const auto length = binary_payload_limit + 1;
    for (std::size_t i = 0; i < 8; ++i)
        oversized[4 + i] = static_cast<char>((static_cast<std::uint64_t>(length) >> (56 - 8*i)) & 0xff);
    reject([&] { deserialize_binary(oversized, larger_limit); });
}
