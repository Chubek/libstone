#include "../records.hpp"
#include <cassert>
#include <functional>
#include <iostream>
using namespace quoinstone::document::records;
static void fails(const std::function<void()>& f) { bool bad = false; try { f(); } catch (const Error&) { bad = true; } assert(bad); }
int main() {
    Service s;
    auto base = s.eval(R"(\record{{name}{\text{Ada}}{data}{\variant{Pair}{{\text{one}}{\text{two}}}}})");
    auto obj = s.eval(R"(\record{})");
    s.bind("base", base); s.bind("obj", obj); s.bind("alias", obj);
    s.eval(R"(\prototype{\var{obj}}{\var{base}})");
    assert(s.eval(R"(\get{\var{alias}}{name})").as_text() == "Ada");
    assert(!obj.has_own("name"));
    fails([&] { (void)s.eval(R"(\own{\var{obj}}{name})"); });
    base.set_field("name", Value::text("Grace"));
    assert(obj.field("name").as_text() == "Grace");
    s.eval(R"(\set{\var{alias}}{name}{\text{local}})");
    assert(obj.own_field("name").as_text() == "local");
    obj.erase_field("name"); assert(obj.field("name").as_text() == "Grace");
    fails([&] { base.set_prototype(obj); });
    assert(!base.has_prototype());
    auto self = s.eval(R"(\receive{\var{obj}}{self}{{name}{n}}{\var{self}})");
    assert(self.same_identity(obj));
    assert(s.eval(R"(\receive{\var{obj}}{self}{{name}{n}}{\var{n}})").as_text() == "Grace");
    auto result = s.eval(R"(\case{\get{\var{obj}}{data}}{{None}{}{\text{bad}}{Pair}{{a}{b}}{\record{{first}{\var{a}}{second}{\var{b}}}}})");
    assert(result.field("second").as_text() == "two");
    assert(s.eval(R"(\case{\variant{None}{}}{{None}{}{\text{empty}}})").as_text() == "empty");
    fails([&] { s.eval(R"(\case{\variant{X}{{\text{a}}}}{{X}{}{\text{bad}}})"); });
    fails([&] { s.eval(R"(\record{{a}{\text{x}}{a}{\text{y}}})"); });
    fails([&] { s.eval(R"(\get{\var{obj}}{absent})"); });
    fails([&] { s.eval(R"(\receive{\var{obj}}{self}{{name}{self}}{\var{self}})"); });
    fails([&] { s.eval(R"(\text{unclosed) "); });
    fails([&] { s.eval(R"(\case{\variant{X}{}}{{Y}{}{\text{no}}})"); });
    auto opaque = Value::opaque("closure", std::make_shared<int>(42)); obj.set_field("fn", opaque);
    assert(*std::static_pointer_cast<const int>(obj.field("fn").opaque_object()) == 42);
    Service::Limits limits; limits.depth = 2; Service small(limits);
    fails([&] { small.eval(R"(\get{\get{\record{{x}{\record{}}}}{x}}{x})"); });
    Service::Limits tiny; tiny.items = 1; Service restricted(tiny);
    fails([&] { restricted.eval(R"(\variant{Pair}{{\text{a}}{\text{b}}})"); });
    tiny.items = 256; tiny.input_bytes = 3; Service short_input(tiny);
    fails([&] { short_input.eval(R"(\text{a})"); });
    Service independent; fails([&] { independent.lookup("obj"); });
    obj.clear_prototype(); fails([&] { obj.field("name"); });
    std::cout << "records tests passed\n";
}
