// ===========================================================================
// dynamo-semantic — standalone CLI reaching the FROZEN canonical C++ semantic
// model. Built and dispatched by the `dynamo semantic <FILE>` driver verb.
//
// Standalone compile (no link deps; everything is header-only):
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/src/semantic_tool.cpp -o /tmp/dynamo-semantic
// (join the two lines above, or keep them on one line, when pasting).
//
// Exit codes: 2 = usage, 1 = runtime error (malformed/unreadable input),
// 0 = success (report printed on stdout, one line).
// ===========================================================================

#include <dynamo/semantic_host.hpp>

#include <exception>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: dynamo-semantic <file.sem.json>\n";
        return 2;
    }
    try {
        std::cout << dynamo::sem::a13::semantic_report_file(argv[1]) << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "dynamo-semantic: " << e.what() << "\n";
        return 1;
    }
}
