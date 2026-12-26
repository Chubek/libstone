#pragma once

#include <memory>
#include <string>
#include <string_view>

namespace quoinstone::document {
namespace format_io { class Writer; class Reader; }

// Per-document evaluator. Function values are distinct from TeX token macros.
class Functions {
public:
    Functions();
    ~Functions();
    Functions(const Functions&) = delete;
    Functions& operator=(const Functions&) = delete;

    void define(std::string_view name, std::string_view expression);
    void execute(std::string_view expression);
    std::string evaluate(std::string_view expression);
    struct Output { std::string text; bool literal = false; };
    Output output(std::string_view expression);
    void dump(format_io::Writer&) const;
    void load(format_io::Reader&);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
