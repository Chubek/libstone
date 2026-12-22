#include <quoinstone/latex.hpp>
#include <quoinstone/tex.hpp>
#include <postscript/math.hpp>
#include <iostream>

int main() {
    quoinstone::tex::Options options;
    options.format = quoinstone::tex::Format::text;
    auto plain = quoinstone::tex::make_engine().compile("plain text", options);
    auto latex = quoinstone::latex::make_engine().compile("\\section{Heading}", options);
    if (!plain || !latex || plain.bytes.find("plain text") == std::string::npos ||
        latex.bytes.find("Heading") == std::string::npos) {
        std::cerr << "installed SDK consumer failed\n";
        return 1;
    }
    return 0;
}
