#include "cli/app.hpp"

#include <cstdlib>
#include <iostream>

int main(int argc, char **argv) {
    try {
        dompod::cli::AppConfig config;
        dompod::cli::App app(config);
        return app.run(argc, argv);
    } catch (const std::exception &e) {
        std::cerr << "dompod: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
}
