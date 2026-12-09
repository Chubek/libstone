#include <qmr/Qmr.hpp>

#include <chrono>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

int main() {
    using namespace moonstone::qmr;
    try {
        Options options;
        options.limits.max_output_bytes = 16 * 1024;
        options.limits.max_memory_bytes = 8 * 1024 * 1024;
        options.limits.max_duration = std::chrono::milliseconds(1000);
        options.cache = std::make_shared<ProgramCache>(64 * 1024);
        // A virtual resolver must return a stable identity, not a new name per call.
        options.resolver = [](std::string_view name, std::string_view)
            -> std::optional<Source> {
            if (name == "badge.qmr")
                return Source{"memory:/badge.qmr",
                              "<span>{{ vars.label }}</span>"};
            return std::nullopt;
        };
        const Engine engine(options);
        Context model{
            {"user", Value::Object{{"name", "Ada & Grace"}}},
            {"count", 2},
            // Only fixed, host-owned markup is trusted. This does not sanitize it.
            {"badge", SafeHtml{"<strong>reviewed</strong>"}},
        };
        const std::string source =
            "<h1>{{ data.user.name }}</h1>"
            "{% include 'badge.qmr', {label=data.count} %} {{ data.badge }}\n";
        const std::string expected =
            "<h1>Ada &amp; Grace</h1><span>2</span> <strong>reviewed</strong>\n";
        const auto first = engine.render(source, model, "memory:/page.qmr");
        const auto second = engine.render(source, model, "memory:/page.qmr");
        if (first != expected || second != expected || options.cache->entries() != 2)
            throw std::runtime_error("unexpected render or cache result");
        std::cout << first << "cached programs: " << options.cache->entries() << '\n';

        // Engine errors preserve the originating template's name and position.
        try {
            (void)engine.render("{{ data.missing.field }}", {}, "broken.qmr");
        } catch (const Error &error) {
            if (error.code() != "QMR_EVALUATE" || error.file() != "broken.qmr" ||
                error.line() != 1 || error.column() != 1)
                throw;
            std::cout << "diagnostic: " << error.file() << ':' << error.line()
                      << ':' << error.column() << " (" << error.code() << ")\n";
            return 0;
        }
        throw std::runtime_error("expected a missing-field error");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
