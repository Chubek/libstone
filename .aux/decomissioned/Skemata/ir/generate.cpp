#include <dynamo/ldynamo.hpp>

#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: skml-ir-generate PROFILE OUTPUT\n";
        return 2;
    }

    try {
        std::ifstream profile(argv[1], std::ios::binary);
        if (!profile)
            throw std::runtime_error(std::string("cannot read profile: ") + argv[1]);
        const std::string source(std::istreambuf_iterator<char>{profile}, {});
        const auto model = dynamo::build({"skml", "linear", {argv[1], source}, {}});
        const auto header = dynamo::emit_c11(model);

        std::ofstream output(argv[2], std::ios::binary);
        output << header;
        output.close();
        if (!output)
            throw std::runtime_error(std::string("cannot write header: ") + argv[2]);
    } catch (const std::exception& error) {
        std::cerr << "skml-ir-generate: " << error.what() << '\n';
        return 1;
    }
}
