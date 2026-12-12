#include <ccamr/ast_sexpr.hpp>
#include <fstream>
#include <iostream>
#include <map>
#include <iterator>
#include <stdexcept>

int main(int argc, char **argv) try {
    if (argc != 5 && argc != 6)
        throw std::runtime_error("ast source format scope memory|file|mmap [path]");
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) throw std::runtime_error("cannot read source");
    std::string source((std::istreambuf_iterator<char>(in)), {});
    auto chunk = ccamr::parse(source);
    using Format = ccamr::sexpr::Format;
    const std::map<std::string, Format> formats{
        {"sexpr", Format::sexpr}, {"json", Format::json},
        {"yaml", Format::yaml}, {"bson", Format::bson}};
    ccamr::sexpr::Options options;
    options.format = formats.at(argv[2]);
    std::string scope = argv[3], sink = argv[4], bytes;
    if (chunk.directives.empty()) throw std::runtime_error("missing directives");
    if (scope == "chunk") bytes = ccamr::sexpr::serialize(chunk, options);
    else if (scope == "block") bytes = ccamr::sexpr::serialize(chunk.body, options);
    else {
        if (chunk.body.statements.empty()) throw std::runtime_error("empty module");
        const auto &stmt = *chunk.body.statements.back();
        if (scope == "stmt") bytes = ccamr::sexpr::serialize(stmt, options);
        else if (scope == "expr") {
            auto ret = stmt.get<ccamr::ReturnStmt>();
            if (!ret || ret->values.empty())
                throw std::runtime_error("expected final return value");
            bytes = ccamr::sexpr::serialize(*ret->values.front(), options);
        } else throw std::runtime_error("unknown scope");
    }
    if (sink == "memory" && argc == 5) {
        std::cout.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return std::cout ? 0 : 1;
    }
    if (argc != 6 || std::string(argv[1]) == argv[5])
        throw std::runtime_error("supply a distinct output path");
    if (sink == "file") {
        ccamr::sexpr::FileSink out(argv[5]); out.write(bytes); out.finish();
    } else if (sink == "mmap") {
        ccamr::sexpr::MmapSink out(argv[5], bytes.size());
        out.write(bytes); out.finish();
    } else throw std::runtime_error("unknown sink");
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
