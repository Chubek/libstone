#include "../../include/domtex/domtex.h"
#include "../../core/postscript_output.h"
#include "../quointex_sdk.h"

#include <postscript/output.hpp>
#include <postscript/pdf.hpp>
#include <postscript/session.hpp>

#include <iostream>
#include <string>

int main() {
    quointex::SDK sdk;
    sdk.define("hello", "Hello #1", {"name"});
    quotex::Engine engine;
    auto result = quotex::compile_postscript(engine, sdk.prepare("\\hello{world}"));
    if (!result || result.pages != 1 || result.source.find("%!PS") != 0) {
        std::cerr << "QuoinTeX PostScript failed: " << result.error << '\n';
        return 1;
    }

    quoinstone::postscript::PageCollector pages(1024);
    quoinstone::postscript::SessionOptions options;
    options.output = &pages;
    options.execution_step_limit = 65536;
    options.instruction_limit = 100000000;
    quoinstone::postscript::Session session(options);
    const auto execution = session.evaluate(result.source);
    if (!execution.error.empty() || pages.pages().size() != result.pages) {
        std::cerr << "PostScript execution failed: " << execution.error << '\n';
        return 1;
    }
    const auto pdf = quoinstone::postscript::encode_pdf(pages.pages());
    if (pdf.find("%PDF-") != 0 || pdf.find("%%EOF") == std::string::npos) {
        std::cerr << "Invalid PDF envelope\n";
        return 1;
    }
}
