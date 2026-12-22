#include "qmr_template.h"

#include <iostream>
#include <stdexcept>
#include <string>

int main() {
    using namespace moonstone::qmr;
    using quointex::templating::QmrTemplate;
    try {
        Options options;
        options.codec = Codec::Html; // TeX always uses plain output.
        options.resolver = [](std::string_view name, std::string_view)
            -> std::optional<Source> {
            if (name == "part") return Source{"part", "{{ data.name }}"};
            return std::nullopt;
        };
        QmrTemplate renderer(options);
        Context context{{"name", "A & B"}};
        const auto text = renderer.render(
            "\\textbf{ {% include 'part' %}}", context, "letter.qmr");
        if (text != "\\textbf{ A & B}") throw std::runtime_error(text);
        try {
            (void)renderer.render("{{ data.missing.field }}", {}, "broken.qmr");
            throw std::runtime_error("expected render error");
        } catch (const Error& error) {
            if (error.file() != "broken.qmr" || error.code() != "QMR_EVALUATE")
                throw;
        }
        Options limited;
        limited.limits.max_output_bytes = 3;
        bool rejected = false;
        try {
            (void)QmrTemplate(limited).render("1234");
        } catch (const std::exception& error) {
            rejected = std::string(error.what()).find("QMR_OUTPUT_LIMIT") != std::string::npos;
        }
        if (!rejected) throw std::runtime_error("expected output limit");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
