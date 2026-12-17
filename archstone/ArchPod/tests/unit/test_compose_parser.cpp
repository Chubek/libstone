#include "compose/compose_parser.hpp"
#include <cassert>
#include <iostream>

int main() {
    std::string yaml = R"(
version: "3.8"
services:
  web:
    image: nginx:latest
  db:
    image: postgres:15
)";

    dompod::compose::ComposeParser parser;
    auto file = parser.parse_string(yaml);
    assert(file.services.size() == 2);
    assert(file.services["web"].image == "nginx:latest");

    std::cout << "test_compose_parser: PASSED" << std::endl;
    return 0;
}
