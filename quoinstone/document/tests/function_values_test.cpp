#include "../functions.hpp"
#include <iostream>
#include <stdexcept>
#include <string>

using quoinstone::document::Functions;

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() try {
    Functions f;
    f.define("maker", R"(\qfn{x}{\qfn{y}{\qconcat{\qvar{x}}{\qvar{y}}}})");
    f.define("closed", R"(\qcall{\qvar{maker}}{\qtext{hello }})");
    check(f.evaluate(R"(\qcall{\qvar{closed}}{\qtext{world}})") == "hello world", "closure");
    f.define("object", R"(\qrecord{})");
    f.execute(R"(\qset{\qvar{object}}{self}{\qvar{object}})");
    f.execute(R"(\qset{\qvar{object}}{closure}{\qlet{captured}{\qvar{object}}{\qfn{x}{\qvar{captured}}}})");
    f.define("sum", R"(\qfn{n}{\qifzero{\qvar{n}}{\qtext{0}}{\qadd{\qvar{n}}{\qcall{\qvar{sum}}{\qadd{\qvar{n}}{\qtext{-1}}}}}})");
    check(f.evaluate(R"(\qcall{\qvar{sum}}{\qtext{5}})") == "15", "recursive function");
    bool failed = false;
    try { (void)f.evaluate(R"(\qcase{\qvariant{Some}{{\qtext{x}}}}{{Some}{}{\qtext{x}}})"); }
    catch (const std::exception&) { failed = true; }
    check(failed, "variant arity must be checked");
    std::cout << "function value tests passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
