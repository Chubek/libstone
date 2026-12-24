#include <postscript/interpreter.hpp>
#include <postscript/dvi.hpp>
#include <postscript/math.hpp>
#include <postscript/pdf.hpp>
#include <postscript/session.hpp>
#include <exception>
#include <iostream>
#include <iterator>
#include <string_view>
#include <stdexcept>

#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) try {
    const bool pdf = argc == 2 && std::string_view(argv[1]) == "--pdf";
    const bool dvi_pdf = argc == 2 && std::string_view(argv[1]) == "--dvi-pdf";
    const bool mathml = argc == 2 && std::string_view(argv[1]) == "--mathml";
    if (argc != 1 && !pdf && !mathml && !dvi_pdf) {
        std::cerr << "usage: quoin-ps [--pdf|--mathml] < input.ps\n"
                     "       quoin-ps --dvi-pdf < input.dvi\n";
        return 2;
    }
#ifdef _WIN32
    if ((pdf || dvi_pdf) && (_setmode(_fileno(stdin), _O_BINARY) == -1 ||
                _setmode(_fileno(stdout), _O_BINARY) == -1 ||
                _setmode(_fileno(stderr), _O_BINARY) == -1)) {
        std::cerr << "unable to set binary I/O mode\n";
        return 2;
    }
#endif
    std::string input;
    if (dvi_pdf) {
        char buffer[8192];
        while (std::cin.read(buffer, sizeof buffer) || std::cin.gcount()) {
            input.append(buffer, static_cast<std::size_t>(std::cin.gcount()));
            if (input.size() > 128 * 1024 * 1024) throw std::runtime_error("DVI input limit");
        }
        if (!std::cin.eof()) throw std::runtime_error("read failed");
        const auto rendered = quoinstone::postscript::dvi_to_pdf(input);
        std::cout.write(rendered.bytes.data(), static_cast<std::streamsize>(rendered.bytes.size()));
        return std::cout.flush() ? 0 : 2;
    }
    if(mathml){char buf[8192];while(std::cin.read(buf,sizeof buf)||std::cin.gcount()){input.append(buf,static_cast<size_t>(std::cin.gcount()));if(input.size()>128*1024*1024)throw std::runtime_error("PostScript input limit");}if(!std::cin.eof())throw std::runtime_error("read failed");
        std::cout<<quoinstone::postscript::math::mathml_document(quoinstone::postscript::math::decode_comments(input));return std::cout?0:2;}
    input.assign(std::istreambuf_iterator<char>{std::cin}, {});
    namespace ps = quoinstone::postscript;
    ps::PageCollector pages(1024);
    ps::SessionOptions options;
    options.output = &pages;
    // Outlined text emitted by TeX needs a larger budget than stack jobs.
    options.instruction_limit = 100000000;
    options.execution_step_limit = 65536;
    const auto result = pdf ? ps::Session(options).evaluate(input)
                            : ps::evaluate(input);
    auto& guest_output = pdf ? std::cerr : std::cout;
    guest_output.write(result.stdout_bytes.data(),
                       static_cast<std::streamsize>(result.stdout_bytes.size()));
    if (!result.error.empty()) {
        std::cerr << result.error << " at byte " << result.offset << '\n';
        return 1;
    }
    if (pdf) {
        const auto bytes = ps::encode_pdf(pages.pages());
        std::cout.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    } else if (!result.stack.empty() || result.stdout_bytes.empty()) {
        std::cout << result.stack << '\n';
    }
    if (std::cout.flush()) return 0;
    std::cerr << "unable to write output\n";
    return 2;
} catch (const std::exception& e) {
    std::cerr << "quoin-ps: " << e.what() << '\n';
    return 2;
}
