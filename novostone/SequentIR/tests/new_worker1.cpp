#include "sequentir/ir.hpp"
#include <cassert>
#include <istream>
#include <streambuf>
#include <string>
using namespace sequentir;

template<class F> void reject(F f) {
    bool rejected = false;
    try { f(); } catch (const Error&) { rejected = true; }
    assert(rejected);
}

// Signal a non-EOF input failure immediately after the final newline.
class FailingBuffer : public std::streambuf {
    std::string text_;
    std::size_t pos_ = 0;
public:
    std::istream* owner = nullptr;
    explicit FailingBuffer(std::string text) : text_(std::move(text)) {}
    int_type underflow() override {
        return pos_ == text_.size() ? traits_type::eof() : traits_type::to_int_type(text_[pos_]);
    }
    int_type uflow() override {
        auto ch = underflow();
        if (!traits_type::eq_int_type(ch, traits_type::eof()) && ++pos_ == text_.size())
            owner->setstate(std::ios::failbit);
        return ch;
    }
};

int main() {
    const std::string pre = "sequent 1\nfunc f u32\n";
    auto branching = parse(pre +
        "join entry r:lin:u32 b:bool\nbranch b yes r | no r\n"
        "join yes x:lin:u32\ncut release x -> y:u32\nreturn y\n"
        "join no x:lin:u32\ncut release x -> y:u32\nreturn y\nend\n");
    assert(evaluate(branching, "f", {7, 0}) == 7);
    assert(evaluate(branching, "f", {8, 1}) == 8);
    assert(serialize(parse(serialize(branching))) == serialize(branching));
    reject([&] { parse(pre +
        "join entry r:lin:u32 b:bool\nbranch b yes r | no\n"
        "join yes x:lin:u32\ncut release x -> y:u32\nreturn y\n"
        "join no\nreturn 0\nend\n"); });
    reject([&] { parse(pre +
        "join entry r:aff:u32\ncut release r -> x:u32\n"
        "cut release r -> y:u32\nreturn x\nend\n"); });
    reject([&] { parse(pre +
        "join entry r:lin:u32\njump next r r\n"
        "join next a:lin:u32 b:lin:u32\ncut release a -> x:u32\n"
        "cut release b -> y:u32\nreturn x\nend\n"); });
    auto calls = parse(
        "sequent 1\nextern ext u32 native pkg sym u32\n"
        "func f u32\njoin entry x:u32\ncut call.g x -> y:u32\nreturn y\nend\n"
        "func g u32\njoin entry x:u32\ncut call.ext x -> y:u32\nreturn y\nend\n");
    assert(evaluate(calls, "f", {9}, 20,
        [](const External&, const std::vector<std::uint32_t>& args) { return args[0] + 1; }) == 10);
    reject([] { parse("sequent 1\nfunc f u32\njoin entry\ncut call.missing -> x:u32\nreturn x\nend\n"); });
    reject([] { parse("sequent 1\nfunc f u32\njoin entry\ncut call.g true -> x:u32\nreturn x\nend\n"
                      "func g u32\njoin entry x:u32\nreturn x\nend\n"); });
    FailingBuffer buffer("sequent 1\nfunc f u32\njoin entry\nreturn 0\nend\n");
    std::istream in(&buffer);
    buffer.owner = &in;
    reject([&] { deserialize(in); });
}
