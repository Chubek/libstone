#include "qmr_document.hpp"
#include <quoinstone/tex.hpp>

#include <iostream>
#include <stdexcept>
#include <string>

static void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main() {
    try {
        namespace qmr = moonstone::qmr;
        auto compiler = quoinstone::tex::make_engine();
        qmr::Context context{{"name", "Ada"}};
        qmr::Options options;
        options.resolver = [](std::string_view name, std::string_view)
            -> std::optional<qmr::Source> {
            if (name == "greeting") return qmr::Source{"greeting", "Hello {{ data.name }}"};
            return std::nullopt;
        };
        quoinstone::integrations::enable_qmr_document(compiler, context, options, "letter.qmr");
        context["name"] = "changed";
        quoinstone::document::Options output;
        output.format = quoinstone::document::Format::text;
        auto result = compiler.compile("{% include 'greeting' %}", output);
        check(bool(result) && result.bytes.find("Hello Ada") != std::string::npos,
              "template did not reach document output");
        result = compiler.compile("{{ data.missing.field }}", output);
        check(!result && result.error.find("letter.qmr") != std::string::npos,
              "template error was not propagated");
        result = compiler.compile("{% include 'unknown' %}", output);
        check(!result, "missing include succeeded");
        result = compiler.compile("{{ data.name }}", output);
        check(bool(result) && result.bytes.find("Ada") != std::string::npos,
              "compiler did not recover after an error");

        auto limited = quoinstone::tex::make_engine();
        qmr::Options limits;
        limits.limits.max_output_bytes = 3;
        quoinstone::integrations::enable_qmr_document(limited, {}, limits);
        result = limited.compile("1234", output);
        check(!result && result.error.find("QMR_OUTPUT_LIMIT") != std::string::npos,
              "output limit was not propagated");

        auto no_resolver = quoinstone::document::Compiler{};
        quoinstone::integrations::enable_qmr_document(no_resolver);
        result = no_resolver.compile("{% include 'greeting' %}", output);
        check(!result && result.error.find("no include resolver") != std::string::npos,
              "include unexpectedly used an implicit resolver");

        auto plain = quoinstone::tex::make_engine();
        result = plain.compile("{{ data.name }}", output);
        check(bool(result) && result.bytes.find("data.name") != std::string::npos,
              "QMR unexpectedly enabled by default");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
