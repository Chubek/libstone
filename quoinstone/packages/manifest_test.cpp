#include "manifest.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace quoinstone::packages;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class F> void rejects(F f) {
    try { f(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("expected rejection");
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "provide temporary manifest path");
        const auto a = parse_manifest("# example\npackage a@1\nrequires c@1\nrequires b@2\n");
        const auto b = parse_manifest("package b@2\r\nrequires c@1\r\n");
        const auto c = parse_manifest("package c@1\n");
        const std::set<Id> approved{a.id, b.id, c.id};
        const std::vector<Id> expected{c.id, b.id, a.id};
        check(resolve({a, b, c}, {a.id}, approved) == expected, "topological order");
        check(resolve({c, b, a}, {a.id, a.id}, approved) == expected, "stable order");
        check(resolve({a, b, c}, {}, {}).empty(), "empty roots");
        check(resolve({a, b, c}, {b.id, a.id}, approved) == expected, "sorted roots");
        rejects([&] { resolve({a, b}, {a.id}, approved); });
        rejects([&] { resolve({a, b, c}, {a.id}, {a.id, b.id}); });
        rejects([&] { resolve({a, a}, {}, {}); });
        auto cycle = c;
        cycle.dependencies.push_back(a.id);
        rejects([&] { resolve({a, b, cycle}, {a.id}, approved); });
        auto other = parse_manifest("package c@2\n");
        rejects([&] { resolve({a, b, c, other}, {a.id, other.id},
                              {a.id, b.id, c.id, other.id}); });
        rejects([] { parse_manifest("package a@1\nrequires b@1\nrequires b@1\n"); });
        rejects([] { parse_manifest("package a@1\npackage b@1\n"); });
        rejects([] { parse_manifest("package ../a@1\n"); }); // dots alone are allowed, slash is not
        rejects([] { parse_manifest("package a@1\nunknown b@1\n"); });
        rejects([] { parse_manifest("package a@1\nrequires b@1 \n"); });
        rejects([] { parse_manifest("requires a@1\n"); });
        rejects([] { parse_manifest("package " + std::string(65, 'x') + "@1\n"); });
        rejects([] { parse_manifest(std::string(65537, 'x')); });
        rejects([] { resolve(std::vector<Manifest>(257), {}, {}); });
        rejects([] { resolve({}, std::vector<Id>(257, {"a", "1"}), {}); });
        auto invalid = a;
        invalid.dependencies.resize(65, c.id);
        rejects([&] { resolve({invalid}, {}, {}); });
        {
            std::ofstream out(argv[1], std::ios::binary);
            out << "package local@1\n";
            check(bool(out), "write test manifest");
        }
        check(read_manifest(argv[1]).id == Id{"local", "1"}, "read file");
        {
            std::ofstream out(argv[1], std::ios::binary | std::ios::trunc);
            out << std::string(65537, 'x');
            check(bool(out), "write oversized manifest");
        }
        rejects([&] { read_manifest(argv[1]); });
        std::filesystem::remove(argv[1]);
        rejects([&] { read_manifest(argv[1]); });
        std::cout << "package manifest tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
